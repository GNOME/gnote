/*
 * gnote
 *
 * Copyright (C) 2010-2017,2019-2023,2026 Aurimas Cernius
 * Copyright (C) 2009, 2010 Debarshi Ray
 * Copyright (C) 2009 Hubert Figuiere
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */


#include <config.h>

#include <glib.h>
#include <glibmm/i18n.h>
#include <glibmm/miscutils.h>

#include "sharp/map.hpp"
#include "sharp/directory.hpp"
#include "sharp/dynamicmodule.hpp"
#include "sharp/files.hpp"

#include "addinmanager.hpp"
#include "addinpreferencefactory.hpp"
#include "debug.hpp"
#include "iactionmanager.hpp"
#include "ignote.hpp"
#include "notewindow.hpp"
#include "watchers.hpp"
#include "notebooks/notebookapplicationaddin.hpp"
#include "notebooks/notebooknoteaddin.hpp"
#include "synchronization/syncserviceaddin.hpp"




namespace gnote {

namespace {
  template <typename AddinType>
  Glib::ustring get_id_for_addin(const AbstractAddin & addin, const std::map<Glib::ustring, std::unique_ptr<AddinType>> & addins)
  {
    const AddinType *plugin = dynamic_cast<const AddinType*>(&addin);
    if(plugin != NULL) {
      for(const auto & iter : addins) {
        if(iter.second.get() == plugin) {
          return iter.first;
        }
      }
    }
    return "";
  }
}


  AddinManager::AddinManager(IGnote & g, NoteManager & note_manager, Preferences & preferences, const Glib::ustring & conf_dir)
    : m_gnote(g)
    , m_note_manager(note_manager)
    , m_preferences(preferences)
    , m_gnote_conf_dir(conf_dir)
  {
    m_addins_prefs_dir = Glib::build_filename(conf_dir, "addins");
    m_addins_prefs_file = Glib::build_filename(m_addins_prefs_dir,
                                               "global.ini");

    const bool is_first_run
                 = !sharp::directory_exists(m_addins_prefs_dir);

    if (is_first_run)
      g_mkdir_with_parents(m_addins_prefs_dir.c_str(), S_IRWXU);

    initialize_sharp_addins();
  }

  AddinManager::~AddinManager()
  {
  }

  void AddinManager::add_note_addin_info(const Glib::ustring &id, const sharp::DynamicModule * dmod)
  {
    {
      const IdInfoMap::const_iterator iter = m_note_addin_infos.find(id);
      if (m_note_addin_infos.end() != iter) {
        ERR_OUT(_("Note plugin info %s already present"), id.c_str());
        return;
      }
    }

    auto f = dmod->query_interface(NoteAddin::IFACE_NAME);
    if(!f) {
      ERR_OUT(_("%s does not implement %s"), id.c_str(), NoteAddin::IFACE_NAME);
      return;
    }

    load_note_addin(id, f.value().get());
  }

  void AddinManager::load_note_addin(const Glib::ustring &id, sharp::IfaceFactoryBase &f)
  {
    m_note_addin_infos.insert(std::make_pair(id, sharp::IfaceFactoryBase::Ref(f)));
    for(NoteAddinMap::iterator iter = m_note_addins.begin();
        iter != m_note_addins.end(); ++iter) {
      IdAddinMap & id_addin_map = iter->second;
      IdAddinMap::const_iterator it = id_addin_map.find(id);
      if(id_addin_map.end() != it) {
        ERR_OUT(_("Note plugin %s already present"), id.c_str());
        continue;
      }

      m_note_manager.find_by_uri(iter->first, [this, id, &f, &id_addin_map](NoteBase & note) {
        NoteAddin *const addin = dynamic_cast<NoteAddin*>(f());
        if(addin) {
          addin->initialize(m_gnote, std::static_pointer_cast<Note>(note.shared_from_this()));
          id_addin_map.insert(std::make_pair(id, addin));
        }
      });
    }
  }

  void AddinManager::erase_note_addin_info(const Glib::ustring & id)
  {
    {
      const IdInfoMap::iterator iter = m_note_addin_infos.find(id);
      if (m_note_addin_infos.end() == iter) {
        ERR_OUT(_("Note plugin info %s is absent"), id.c_str());
        return;
      }

      m_note_addin_infos.erase(iter);
    }

    {
      for(NoteAddinMap::iterator iter = m_note_addins.begin();
          iter != m_note_addins.end(); ++iter) {
        IdAddinMap & id_addin_map = iter->second;
        IdAddinMap::iterator it = id_addin_map.find(id);
        if (id_addin_map.end() == it) {
          ERR_OUT(_("Note plugin %s is absent"), id.c_str());
          continue;
        }

        it->second->dispose(true);
        id_addin_map.erase(it);
      }
    }
  }

  void AddinManager::add_note_view_plugin_info(const Glib::ustring &id, const sharp::DynamicModule *dmod)
  {
    auto iter = m_note_view_plugin_infos.find(id);
    if(m_note_view_plugin_infos.end() != iter) {
      ERR_OUT("Note view plugin infor %s already present", id.c_str());
      return;
    }

    auto f = dmod->query_interface(NoteViewPlugin::IFACE_NAME);
    if(!f) {
      ERR_OUT(_("%s does not implement %s"), id.c_str(), NoteViewPlugin::IFACE_NAME);
      return;
    }

    DBG_OUT_2("Loading note view plugin %s for each open note", id.c_str());
    m_note_view_plugin_infos.insert(std::make_pair(id, f.value()));
    m_note_manager.for_each([&f](NoteBase &n) {
      auto &note = static_cast<Note&>(n);
      if(note.has_window()) {
        auto p = f.value()();
        if(auto plugin = dynamic_cast<NoteViewPlugin*>(p)) {
          note.get_window()->add_plugin(std::unique_ptr<NoteViewPlugin>(plugin));
        }
        else {
          ERR_OUT("Created plugin in not NoteViewPlugin");
          if(p) {
            delete p;
          }
        }
      }
    });
  }

  void AddinManager::erase_note_view_plugin_info(const Glib::ustring &id)
  {
    auto iter = m_note_view_plugin_infos.find(id);
    if(m_note_view_plugin_infos.end() == iter) {
      ERR_OUT("Note view plugin info %s is absent", id.c_str());
      return;
    }

    auto p = iter->second();
    if(auto plugin = dynamic_cast<NoteViewPlugin*>(p)) {
      DBG_OUT_2("Removing note view plugin %s from each open note", id.c_str());
      auto &type = typeid(*plugin);
      m_note_manager.for_each([&type](NoteBase &n) {
        auto &note = static_cast<Note&>(n);
        if(note.has_window()) {
            note.get_window()->remove_plugin(type);
        }
      });
    }
    else {
      ERR_OUT("Created plugin in not NoteViewPlugin");
    }
    if(p) {
      delete p;
    }

    m_note_view_plugin_infos.erase(iter);
  }

  void AddinManager::load_addin_infos(const Glib::ustring & global_path,
                                      const Glib::ustring & local_path)
  {
    load_addin_infos(global_path);
    load_addin_infos(local_path);
  }

  void AddinManager::load_addin_infos(const Glib::ustring & path)
  {
    std::vector<Glib::ustring> files = sharp::directory_get_files_with_ext(path, ".desktop");
    for(auto file : files) {
      try {
        AddinInfo addin_info(file);
        if(!addin_info.validate(LIBGNOTE_RELEASE, LIBGNOTE_VERSION_INFO)) {
          continue;
        }
        Glib::ustring module = Glib::build_filename(path, addin_info.addin_module());
        if(sharp::file_exists(module + "." + G_MODULE_SUFFIX)) {
          addin_info.addin_module(module);
          m_addin_infos[addin_info.id()] = addin_info;
        }
        else {
          ERR_OUT(_("Failed to find module %s for addin %s"), addin_info.id().c_str(), module.c_str());
        }
      }
      catch(std::exception & e) {
        ERR_OUT(_("Failed to load addin info for %s: %s"), file.c_str(), e.what());
      }
    }
  }

  std::vector<Glib::ustring> AddinManager::get_enabled_addins() const
  {
    std::vector<Glib::ustring> addins;
    bool global_addins_prefs_loaded = true;
    auto global_addins_prefs = Glib::KeyFile::create();
    try {
      global_addins_prefs->load_from_file(m_addins_prefs_file);
    }
    catch(Glib::Error & not_loaded) {
      global_addins_prefs_loaded = false;
    }

    for(AddinInfoMap::const_iterator iter = m_addin_infos.begin(); iter != m_addin_infos.end(); ++iter) {
      if(global_addins_prefs_loaded && global_addins_prefs->has_key("Enabled", iter->first)) {
        if(global_addins_prefs->get_boolean("Enabled", iter->first)) {
          addins.push_back(iter->second.addin_module());
        }
      }
      else if(iter->second.default_enabled()) {
          addins.push_back(iter->second.addin_module());
      }
    }

    return addins;
  }

  void AddinManager::initialize_sharp_addins()
  {
    if (!sharp::directory_exists (m_addins_prefs_dir))
      g_mkdir_with_parents(m_addins_prefs_dir.c_str(), S_IRWXU);

    setup_note_addin<NoteUrlWatcher>(m_preferences.gnote.enable_url_links);
    setup_note_addin<NoteLinkWatcher>(m_preferences.gnote.enable_auto_links);
    setup_app_addin<AppLinkWatcher>(m_preferences.gnote.enable_auto_links);
    setup_note_addin<NoteWikiWatcher>(m_preferences.gnote.enable_wikiwords);

    register_builtin_plugin_factory<NoteRenameWatcher>();
    register_builtin_plugin_factory<NoteSpellChecker>();
    if(m_preferences.gnote.enable_url_links) {
      register_builtin_plugin_factory<NoteUrlWatcher>();
    }
    if(m_preferences.gnote.enable_auto_links) {
      register_app_plugin<AppLinkWatcher>();
      register_builtin_plugin_factory<NoteLinkWatcher>();
    }
    if(m_preferences.gnote.enable_wikiwords) {
      register_builtin_plugin_factory<NoteWikiWatcher>();
    }
    register_builtin_plugin_factory<MouseHandWatcher>();
    register_builtin_plugin_factory<NoteTagsWatcher>();
    register_builtin_plugin_factory<notebooks::NotebookNoteAddin>();
   
    register_app_plugin<notebooks::NotebookApplicationAddin>();

    Glib::ustring global_path = LIBDIR "/" PACKAGE_NAME "/plugins/" PACKAGE_VERSION;
    Glib::ustring local_path = m_gnote_conf_dir + "/plugins";

    load_addin_infos(global_path, local_path);
    std::vector<Glib::ustring> enabled_addins = get_enabled_addins();
    m_module_manager.load_modules(enabled_addins);

    const sharp::ModuleMap & modules = m_module_manager.get_modules();
    for(sharp::ModuleMap::const_iterator iter = modules.begin();
        iter != modules.end(); ++iter) {

      Glib::ustring mod_id = get_info_for_module(iter->first).id();
      sharp::DynamicModule *dmod = iter->second.get();
      if(!dmod) {
        continue;
      }

      dmod->enabled(true); // enable all loaded modules on startup
      add_module_addins(mod_id, dmod);
    }
  }

  template<typename PluginClass>
  void AddinManager::setup_note_addin(Preferences::MonitoredSetting<bool> &setting)
  {
    setting.signal_changed.connect([this, &setting]() {
      if(setting) {
        m_builtin_ifaces.push_back(std::make_unique<sharp::IfaceFactory<PluginClass>>());
        load_note_addin(typeid(PluginClass).name(), sharp::IfaceFactoryBase::Ref(*m_builtin_ifaces.back()));
      }
      else {
        erase_note_addin_info(typeid(PluginClass).name());
      }
    });
  }

  template<typename PluginClass>
  void AddinManager::setup_app_addin(Preferences::MonitoredSetting<bool> &setting)
  {
    setting.signal_changed.connect([this, &setting]() {
      if(setting) {
        auto iter = m_app_addins.find(typeid(PluginClass).name());
        if(iter != m_app_addins.end()) {
          iter->second->initialize();
        }
        else {
          auto addin = PluginClass::create();
          m_app_addins.insert(std::make_pair(typeid(PluginClass).name(), addin));
          addin->initialize(m_gnote, m_note_manager);
        }
      }
      else {
        auto addin = m_app_addins.find(typeid(PluginClass).name());
        if(addin != m_app_addins.end()) {
          addin->second->shutdown();
        }
      }
    });
  }

  void AddinManager::add_module_addins(const Glib::ustring & mod_id, sharp::DynamicModule * dmod)
  {
    if(dmod->is_enabled()) {
      if(auto f = dmod->query_interface(NoteAddin::IFACE_NAME)) {
        m_note_addin_infos.insert(std::make_pair(mod_id, f.value()));
      }
      if(auto f = dmod->query_interface(NoteViewPlugin::IFACE_NAME)) {
        m_note_view_plugin_infos.insert(std::make_pair(mod_id, f.value()));
      }
    }

    query_plugin_interface<AddinPreferenceFactoryBase>(mod_id, *dmod, m_addin_prefs);
    query_plugin_interface<ImportAddin>(mod_id, *dmod, m_import_addins);
    query_plugin_interface<ApplicationAddin>(mod_id, *dmod, m_app_addins);
    query_plugin_interface<sync::SyncServiceAddin>(mod_id, *dmod, m_sync_service_addins);
  }

  template<typename T>
  void AddinManager::query_plugin_interface(const Glib::ustring &mod_id, sharp::DynamicModule &dmod, IdPluginMap<T> &plugin_map)
  {
    if(auto f = dmod.query_interface(T::IFACE_NAME)) {
      if(auto addin = dynamic_cast<T*>((*f)())) {
        plugin_map.insert(std::make_pair(mod_id, addin));
      }
      else {
        ERR_OUT("Failed to create plugin of type %s from interface %s for module %s",
          typeid(T).name(), T::IFACE_NAME, mod_id.c_str());
      }
    }
  }

  AddinInfo AddinManager::get_info_for_module(const Glib::ustring & module) const
  {
    for(AddinInfoMap::const_iterator iter = m_addin_infos.begin();
        iter != m_addin_infos.end(); ++iter) {
      if(iter->second.addin_module() == module) {
        return iter->second;
      }
    }
    return AddinInfo();
  }

  void AddinManager::load_addins_for_note(NoteBase & note)
  {
    auto & uri = note.uri();
    if(m_note_addins.find(uri) != m_note_addins.end()) {
      ERR_OUT(_("Trying to load addins when they are already loaded"));
      return;
    }

    IdAddinMap & loaded(m_note_addins[uri]); // avoid copying the whole map
    for(IdInfoMap::const_iterator iter = m_note_addin_infos.begin();
        iter != m_note_addin_infos.end(); ++iter) {

      const IdInfoMap::value_type & addin_info(*iter); 
      sharp::IInterface* iface = addin_info.second();
      NoteAddin * addin = dynamic_cast<NoteAddin *>(iface);
      if(addin) {
        addin->initialize(m_gnote, std::static_pointer_cast<Note>(note.shared_from_this()));
        loaded.insert(std::make_pair(addin_info.first, addin));
      }
      else {
        ERR_OUT("wrong type for the interface: %s", typeid(*iface).name());
        delete iface;
      }
    }
  }

  std::vector<std::unique_ptr<NoteViewPlugin>> AddinManager::load_plugins_for_note_view()
  {
    std::vector<std::unique_ptr<NoteViewPlugin>> plugins;
    for(auto &info : m_note_view_plugin_infos) {
      auto iface = info.second();
      if(auto plugin = dynamic_cast<NoteViewPlugin*>(iface)) {
        plugins.emplace_back(plugin);
      }
      else {
        ERR_OUT("Wrong type for the interface: %s", typeid(*iface).name());
        delete iface;
      }
    }

    return plugins;
  }

  std::vector<NoteAddin*> AddinManager::get_note_addins(const NoteBase & note) const
  {
    std::vector<NoteAddin*> addins;
    NoteAddinMap::const_iterator iter = m_note_addins.find(note.uri());
    if(iter != m_note_addins.end()) {
      for(IdAddinMap::const_iterator it = iter->second.begin(); it != iter->second.end(); ++it) {
        addins.push_back(it->second.get());
      }
    }

    return addins;
  }

  ApplicationAddin * AddinManager::get_application_addin(
                                     const Glib::ustring & id) const
  {
    auto import_iter = m_import_addins.find(id);

    if (m_import_addins.end() != import_iter)
      return import_iter->second.get();

    const AppAddinMap::const_iterator app_iter
      = m_app_addins.find(id);

    if (m_app_addins.end() != app_iter)
      return app_iter->second.get();

    return 0;
  }

  sync::SyncServiceAddin *AddinManager::get_sync_service_addin(const Glib::ustring & id) const
  {
    auto iter = m_sync_service_addins.find(id);
    if(iter != m_sync_service_addins.end()) {
      return iter->second.get();
    }

    return NULL;
  }

  std::vector<sync::SyncServiceAddin*> AddinManager::get_sync_service_addins() const
  {
    std::vector<sync::SyncServiceAddin*> ret;
    for(auto & plugin : m_sync_service_addins) {
      ret.push_back(plugin.second.get());
    }
    return ret;
  }


  std::vector<ImportAddin*> AddinManager::get_import_addins() const
  {
    std::vector<ImportAddin*> ret;
    for(auto & plugin : m_import_addins) {
      ret.push_back(plugin.second.get());
    }
    return ret;
  }

  void AddinManager::initialize_application_addins() const
  {
    register_addin_actions();
    for(AppAddinMap::const_iterator iter = m_app_addins.begin();
        iter != m_app_addins.end(); ++iter) {
      ApplicationAddin & addin = *iter->second;
      const sharp::DynamicModule * dmod
        = m_module_manager.get_module(iter->first);
      if (!dmod || dmod->is_enabled()) {
        addin.initialize(m_gnote, m_note_manager);
      }
    }
  }

  void AddinManager::initialize_sync_service_addins() const
  {
    for(const auto &iter : m_sync_service_addins) {
      sync::SyncServiceAddin *addin = NULL;
      try {
        addin = iter.second.get();
        const sharp::DynamicModule *dmod = m_module_manager.get_module(iter.first);
        if(!dmod || dmod->is_enabled()) {
          addin->initialize(m_gnote, m_gnote.sync_manager());
        }
      }
      catch(std::exception & e) {
        ERR_OUT("Error calling %s.initialize (): %s", addin->id().c_str(), e.what());

        // TODO: Call something like AddinManager.Disable (addin)
      }
    }
  }

  void AddinManager::shutdown_application_addins() const
  {
    for(AppAddinMap::const_iterator iter = m_app_addins.begin();
        iter != m_app_addins.end(); ++iter) {
      ApplicationAddin & addin = *iter->second;
      const sharp::DynamicModule * dmod
        = m_module_manager.get_module(iter->first);
      if (!dmod || dmod->is_enabled()) {
        try {
          addin.shutdown();
        }
        catch (const sharp::Exception & e) {
          ERR_OUT("Error calling %s.Shutdown (): %s", typeid(addin).name(), e.what());
        }
      }
    }
  }

  void AddinManager::save_addins_prefs() const
  {
    auto global_addins_prefs = Glib::KeyFile::create();
    try {
      global_addins_prefs->load_from_file(m_addins_prefs_file);
    }
    catch (Glib::Error & not_loaded_ignored) {
    }

    const sharp::ModuleMap & modules = m_module_manager.get_modules();
    for(AddinInfoMap::const_iterator iter = m_addin_infos.begin();
        iter != m_addin_infos.end(); ++iter) {
      const Glib::ustring & mod_id = iter->first;
      sharp::ModuleMap::const_iterator mod_iter = modules.find(iter->second.addin_module());
      bool enabled = mod_iter != modules.end() && mod_iter->second->is_enabled();
      global_addins_prefs->set_boolean("Enabled", mod_id, enabled);
    }

    global_addins_prefs->save_to_file(m_addins_prefs_file);
  }

  AddinInfo AddinManager::get_addin_info(const Glib::ustring & id) const
  {
    AddinInfoMap::const_iterator iter = m_addin_infos.find(id);
    if(iter != m_addin_infos.end()) {
      return iter->second;
    }
    return AddinInfo();
  }

  AddinInfo AddinManager::get_addin_info(const AbstractAddin & addin) const
  {
    Glib::ustring id;
    id = get_id_for_addin(addin, m_app_addins);
    if(id.empty()) {
      id = get_id_for_addin(addin, m_sync_service_addins);
    }
    if(id.empty()) {
      id = get_id_for_addin(addin, m_import_addins);
    }
    for(NoteAddinMap::const_iterator iter = m_note_addins.begin();
        id.empty() && iter != m_note_addins.end(); ++iter) {
      id = get_id_for_addin(addin, iter->second);
    }
    if(id.empty()) {
      return AddinInfo();
    }
    return get_addin_info(id);
  }

  bool AddinManager::is_module_loaded(const Glib::ustring & id) const
  {
    AddinInfo info = get_addin_info(id);
    return m_module_manager.get_module(info.addin_module());
  }

  sharp::DynamicModule *AddinManager::get_module(const Glib::ustring & id)
  {
    AddinInfo info = get_addin_info(id);
    sharp::DynamicModule *module = m_module_manager.get_module(info.addin_module());
    if(!module) {
      module = m_module_manager.load_module(info.addin_module());
      if(module) {
        add_module_addins(id, module);
      }
    }
    return module;
  }

  Gtk::Widget * AddinManager::create_addin_preference_widget(const Glib::ustring & id)
  {
    auto iter = m_addin_prefs.find(id);
    if(iter != m_addin_prefs.end()) {
      return iter->second->create_preference_widget(m_gnote, m_gnote.preferences(), m_note_manager);
    }
    return NULL;
  }

  void AddinManager::register_addin_actions() const
  {
    auto & manager(m_gnote.action_manager());
    for(auto & info : m_addin_infos) {
      auto & non_modifying = info.second.non_modifying_actions();
      for(auto & action : info.second.actions()) {
        manager.register_main_window_action(Glib::ustring(action.first), action.second,
          std::find(non_modifying.begin(), non_modifying.end(), action.first) == non_modifying.end());
      }
    }
  }
}
