/*
* gnote
*
* Copyright (C) 2026 Aurimas Cernius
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


#include <stdexcept>

#include "noteviewplugin.hpp"

namespace gnote {

const char *NoteViewPlugin::IFACE_NAME = "gnote::NoteViewPlugin";


NoteViewPlugin::NoteViewPlugin()
  : m_note_view(nullptr)
{
}

void NoteViewPlugin::bind(NoteWindow &window)
{
  if(m_note_view) {
    if(m_note_view != &window) {
      throw std::logic_error("Setting window after it has been set already");
    }
  }

  m_note_view = &window;
  on_bind();
}

void NoteViewPlugin::unbind()
{
  if(m_note_view) {
    on_unbind();
    m_note_view = nullptr;
  }
}

void NoteViewPlugin::foreground()
{
  if(m_note_view) {
    on_note_foregrounded();
  }
}

void NoteViewPlugin::background()
{
  if(m_note_view) {
    on_note_backgrounded();
  }
}

NoteWindow &NoteViewPlugin::get_window()
{
  if(!m_note_view) {
    throw std::runtime_error("Calling get_window when window hasn't been set");
  }
  return *m_note_view;
}

}

