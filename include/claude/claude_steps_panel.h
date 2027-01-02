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


#ifndef CLAUDE_STEPS_PANEL_H
#define CLAUDE_STEPS_PANEL_H

#include <functional>
#include <memory>

#include <kicommon.h>
#include <wx/panel.h>

class CLAUDE_SESSION;
class HTML_WINDOW;
struct CLAUDE_HOST;
class wxButton;
class wxGauge;
class wxStaticText;

/**
 * The list of steps above the chat.  It shows what to do now, with Proceed and Skip.
 */
class KICOMMON_API CLAUDE_STEPS_PANEL : public wxPanel
{
public:
    CLAUDE_STEPS_PANEL( wxWindow* aParent, const CLAUDE_HOST& aHost );

    void SetSession( std::shared_ptr<CLAUDE_SESSION> aSession );

    /// Show the current state of the session.
    void Update() override;

    /// The height that shows all steps without scrolling.
    int WantedHeight() const;

    /// The user saved.  Check the current task and go on as far as possible.
    void DocumentSaved();

    /// The user changed the document.  Light up Save when the current task looks finished.
    void DocumentChanged();

private:
    void     onProceed();
    void     checkTasks();
    void     updateGlow( bool aReadyToSave );
    wxString buildPage() const;

private:
    const CLAUDE_HOST&              m_host;
    std::shared_ptr<CLAUDE_SESSION> m_session;

    wxStaticText* m_count;
    wxGauge*      m_gauge;
    HTML_WINDOW*  m_page;
    wxButton*     m_proceed;
    wxButton*     m_skip;
    wxString      m_shownPage;
    wxString      m_glowing;
    wxString      m_readyTask; ///< Task that was finished but not saved yet
};

#endif // CLAUDE_STEPS_PANEL_H
