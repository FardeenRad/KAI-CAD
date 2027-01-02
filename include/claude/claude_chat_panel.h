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

#include <claude/claude_tasks.h>
#include <kicommon.h>
#include <wx/panel.h>
#include <wx/timer.h>

class CLAUDE_SESSION;
class CLAUDE_STEPS_PANEL;
class HTML_WINDOW;
class wxButton;
class wxHtmlLinkEvent;
class wxSplitterWindow;
class wxStaticText;
class wxTextCtrl;

/**
 * What the chat needs from the window that it is docked in.
 */
struct KICOMMON_API CLAUDE_HOST
{
    /// Name of the window in the tasks, such as "schematic".
    wxString window;

    /// Describes what is open in the window, made when the user sends a message.
    std::function<wxString()> context;

    /// Look if the task is finished.
    std::function<CLAUDE_CHECK_RESULT( const CLAUDE_TASK& )> check;

    /// Light up this button, and no other.  An empty name means no button.
    std::function<void( const wxString& )> glow;
};


/**
 * The docked chat box with the steps above it.  It only displays a #CLAUDE_SESSION, which does
 * the work.
 */
class KICOMMON_API CLAUDE_CHAT_PANEL : public wxPanel
{
public:
    CLAUDE_CHAT_PANEL( wxWindow* aParent, CLAUDE_HOST aHost );
    ~CLAUDE_CHAT_PANEL() override;

    /// Show the conversation of this project.
    void SetProject( const wxString& aProjectPath );

    /// The user saved the document of this window.
    void DocumentSaved();

    /// The user changed the document of this window.  Cheap enough to call for every change.
    void DocumentChanged();

    void ErcFinished();

    const CLAUDE_TASK_LIST& Plan() const;

    static wxString PaneName() { return wxS( "ClaudeChat" ); }

private:
    void onSend();
    void onInputKey( wxKeyEvent& aEvent );
    void onLink( wxHtmlLinkEvent& aEvent );
    void onThemeChanged( wxSysColourChangedEvent& aEvent );
    void refresh();

    /// Give the steps the room that they need, and the chat the rest.
    void fitSteps();

    /// The end of the conversation is visible.
    bool isAtEnd() const;

    wxString buildPage() const;

private:
    CLAUDE_HOST                     m_host;
    std::shared_ptr<CLAUDE_SESSION> m_session;

    wxSplitterWindow*   m_splitter;
    bool                m_sashMoved; ///< The user chose the size of the steps.
    bool                m_scrollToEnd; ///< Waits for a new size.
    CLAUDE_STEPS_PANEL* m_steps;
    wxTimer             m_changeTimer;

    wxStaticText* m_status;
    wxButton*     m_newChat;
    wxButton*     m_signIn;
    HTML_WINDOW*  m_page;
    wxTextCtrl*   m_input;
    wxButton*     m_send;
    wxString      m_shownPage;
};

#endif // CLAUDE_CHAT_PANEL_H
