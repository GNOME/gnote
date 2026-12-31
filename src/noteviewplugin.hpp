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


#ifndef _NOTEVIEWPLUGIN_HPP_
#define _NOTEVIEWPLUGIN_HPP_

#include "abstractaddin.hpp"


namespace gnote {

class NoteWindow;

class NoteViewPlugin
  : public AbstractAddin
{
public:
  static const char *IFACE_NAME;

  NoteViewPlugin();
  void bind(NoteWindow&);
  void unbind();
  void foreground();
  void background();
protected:
  virtual void on_bind() = 0;
  virtual void on_unbind() {}
  virtual void on_note_foregrounded() {}
  virtual void on_note_backgrounded() {}

  NoteWindow &get_window();
private:
  NoteWindow *m_note_view;
};

}

#endif

