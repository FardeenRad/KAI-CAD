/*
 * This program source code file is part of KiCad, a free EDA CAD application.
 *
 * Copyright The KiCad Developers, see AUTHORS.txt for contributors.
 *
 * This program is free software: you can redistribute it and/or modify it
 * under the terms of the GNU General Public License as published by the
 * Free Software Foundation, either version 3 of the License, or (at your
 * option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License along
 * with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#ifndef CLAUDE_CHAT_PANEL_H
#define CLAUDE_CHAT_PANEL_H

#include <functional>
#include <memory>

#include <kicommon.h>
#include <wx/panel.h>

class CLAUDE_SESSION;
class HTML_WINDOW;
class wxButton;
class wxHtmlLinkEvent;
class wxStaticText;
class wxTextCtrl;

/**
 * The docked chat box.  It only displays a #CLAUDE_SESSION, which does the work.
 */
class KICOMMON_API CLAUDE_CHAT_PANEL : public wxPanel
{
public:
    /**
     * @param aContext returns a description of what is open in the window, made when the user
     *                 sends a message.
     */
    CLAUDE_CHAT_PANEL( wxWindow* aParent, std::function<wxString()> aContext );
    ~CLAUDE_CHAT_PANEL() override;

    /// Show the conversation of this project.
    void SetProject( const wxString& aProjectPath );

    static wxString PaneName() { return wxS( "ClaudeChat" ); }

private:
    void onSend();
    void onInputKey( wxKeyEvent& aEvent );
    void onLink( wxHtmlLinkEvent& aEvent );
    void onThemeChanged( wxSysColourChangedEvent& aEvent );
    void refresh();

    wxString buildPage() const;

private:
    std::function<wxString()>       m_context;
    std::shared_ptr<CLAUDE_SESSION> m_session;

    wxStaticText* m_status;
    wxButton*     m_newChat;
    wxButton*     m_signIn;
    HTML_WINDOW*  m_page;
    wxTextCtrl*   m_input;
    wxButton*     m_send;
    wxString      m_shownPage;
};

#endif // CLAUDE_CHAT_PANEL_H
