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


#include <claude/claude_steps_panel.h>

#include <claude/claude_chat_panel.h>
#include <claude/claude_session.h>
#include <string_utils.h>
#include <widgets/html_window.h>

#include <wx/button.h>
#include <wx/gauge.h>
#include <wx/html/htmlcell.h>
#include <wx/intl.h>
#include <wx/settings.h>
#include <wx/sizer.h>
#include <wx/stattext.h>


CLAUDE_STEPS_PANEL::CLAUDE_STEPS_PANEL( wxWindow* aParent, const CLAUDE_HOST& aHost ) :
        wxPanel( aParent ),
        m_host( aHost )
{
    const int   gap = FromDIP( 4 );
    wxBoxSizer* mainSizer = new wxBoxSizer( wxVERTICAL );
    wxBoxSizer* topSizer = new wxBoxSizer( wxHORIZONTAL );
    wxBoxSizer* buttonSizer = new wxBoxSizer( wxHORIZONTAL );

    wxStaticText* title = new wxStaticText( this, wxID_ANY, _( "Steps" ) );
    title->SetFont( title->GetFont().Bold() );
    m_count = new wxStaticText( this, wxID_ANY, wxEmptyString );

    topSizer->Add( title, 1, wxALIGN_CENTER_VERTICAL );
    topSizer->Add( m_count, 0, wxALIGN_CENTER_VERTICAL );

    m_gauge = new wxGauge( this, wxID_ANY, 1, wxDefaultPosition, FromDIP( wxSize( -1, 5 ) ),
                           wxGA_HORIZONTAL | wxGA_SMOOTH );
    m_page = new HTML_WINDOW( this, wxID_ANY, wxDefaultPosition, wxDefaultSize,
                              wxHW_SCROLLBAR_AUTO );
    m_page->SetBorders( gap );

    m_proceed = new wxButton( this, wxID_ANY, _( "Proceed" ) );
    m_skip = new wxButton( this, wxID_ANY, _( "Skip" ) );
    buttonSizer->Add( m_proceed, 1 );
    buttonSizer->Add( m_skip, 0, wxLEFT, gap );

    mainSizer->Add( topSizer, 0, wxEXPAND | wxLEFT | wxRIGHT | wxTOP, gap );
    mainSizer->Add( m_gauge, 0, wxEXPAND | wxALL, gap );
    mainSizer->Add( m_page, 1, wxEXPAND );
    mainSizer->Add( buttonSizer, 0, wxEXPAND | wxALL, gap );
    SetSizer( mainSizer );

    m_proceed->Bind( wxEVT_BUTTON,
                     [this]( wxCommandEvent& )
                     {
                         onProceed();
                     } );

    m_skip->Bind( wxEVT_BUTTON,
                  [this]( wxCommandEvent& )
                  {
                      m_session->SkipTask();
                  } );
}


void CLAUDE_STEPS_PANEL::SetSession( std::shared_ptr<CLAUDE_SESSION> aSession )
{
    m_session = std::move( aSession );
    m_readyTask.clear();
}


void CLAUDE_STEPS_PANEL::checkTasks()
{
    bool finishedOne = false;

    // Several tasks can be finished at once.
    while( const CLAUDE_TASK* task = m_session->Tasks().Current() )
    {
        if( task->check == CLAUDE_TASK::CHECK::ASK || !m_host.check )
            break;

        CLAUDE_CHECK_RESULT result = m_host.check( *task );

        // The user has only just got here, so don't complain that it is not done yet.
        if( finishedOne && result.kind == CLAUDE_CHECK_RESULT::KIND::NOT_YET )
            break;

        if( !m_session->HandleCheck( result ) )
            break;

        finishedOne = true;
    }

    if( !m_host.check )
        return;

    // A part or a wire of an earlier step can be gone by now.
    for( const CLAUDE_TASK& task : m_session->Tasks().Tasks() )
    {
        if( task.state != CLAUDE_TASK::STATE::DONE
            || ( task.check != CLAUDE_TASK::CHECK::SYMBOL
                 && task.check != CLAUDE_TASK::CHECK::CONNECTED ) )
        {
            continue;
        }

        CLAUDE_CHECK_RESULT result = m_host.check( task );

        if( result.kind == CLAUDE_CHECK_RESULT::KIND::NOT_YET
            || result.kind == CLAUDE_CHECK_RESULT::KIND::WRONG )
        {
            m_session->ReopenTask( wxString( task.id ), result.reason );
            break;
        }
    }
}


void CLAUDE_STEPS_PANEL::DocumentSaved()
{
    m_readyTask.clear();

    checkTasks();
    Update();
}


void CLAUDE_STEPS_PANEL::DocumentChanged()
{
    const CLAUDE_TASK* task = m_session->Tasks().Current();

    m_readyTask.clear();

    if( task && m_host.check
        && ( task->check == CLAUDE_TASK::CHECK::SYMBOL
             || task->check == CLAUDE_TASK::CHECK::CONNECTED )
        && m_host.check( *task ).kind == CLAUDE_CHECK_RESULT::KIND::PASSED )
    {
        m_readyTask = task->id;
    }

    Update();
}


void CLAUDE_STEPS_PANEL::onProceed()
{
    const CLAUDE_TASK* task = m_session->Tasks().Current();
    wxString           context = m_host.context ? m_host.context() : wxString();

    if( m_session->Tasks().IsEmpty() )
    {
        m_session->Send( _( "Proceed. Write the steps for this plan." ), context );
    }
    else if( !task )
    {
        m_session->Send( _( "All steps are finished. What is next?" ), context );
    }
    else if( task->check == CLAUDE_TASK::CHECK::ASK )
    {
        m_session->Send( wxString::Format( _( "I finished this step: %s. Please check it." ),
                                           task->title ),
                         context );
    }
    else
    {
        checkTasks();
    }
}


int CLAUDE_STEPS_PANEL::WantedHeight() const
{
    wxHtmlContainerCell* content = m_page->GetInternalRepresentation();

    return GetSize().y - m_page->GetClientSize().y + ( content ? content->GetHeight() : 0 )
           + FromDIP( 8 );
}


void CLAUDE_STEPS_PANEL::updateGlow( bool aReadyToSave )
{
    const CLAUDE_TASK* task = m_session->Tasks().Current();
    wxString           button;

    if( aReadyToSave )
        button = wxS( "save" );
    else if( task )
        button = task->button;

    if( button == m_glowing )
        return;

    m_glowing = button;

    if( m_host.glow )
        m_host.glow( button );
}


void CLAUDE_STEPS_PANEL::Update()
{
    const CLAUDE_TASK_LIST& list = m_session->Tasks();
    const CLAUDE_TASK*      task = list.Current();

    // An open editor needs no Proceed.
    if( task && task->check == CLAUDE_TASK::CHECK::WINDOW && task->window == m_host.window )
    {
        // This runs inside a notification of the session.
        CallAfter(
                [this]()
                {
                    const CLAUDE_TASK* current = m_session->Tasks().Current();

                    if( current && current->check == CLAUDE_TASK::CHECK::WINDOW
                        && current->window == m_host.window )
                    {
                        m_session->HandleCheck( { CLAUDE_CHECK_RESULT::KIND::PASSED,
                                                  wxEmptyString } );
                    }
                } );
    }

    bool signedIn = m_session->Account() == CLAUDE_SESSION::ACCOUNT::SIGNED_IN;
    bool asksClaude = !task || task->check == CLAUDE_TASK::CHECK::ASK;
    bool canAsk = signedIn && !m_session->IsBusy()
                  && ( !list.IsEmpty() || !m_session->Messages().empty() );

    m_proceed->Enable( !asksClaude || canAsk );
    m_skip->Enable( task && task->state == CLAUDE_TASK::STATE::TODO );

    wxString count;

    if( !list.IsEmpty() )
        count = wxString::Format( _( "%d of %d done" ), list.CountDone(), (int) list.Tasks().size() );

    if( m_count->GetLabel() != count )
    {
        m_count->SetLabel( count );
        Layout();
    }

    m_gauge->SetRange( std::max<int>( 1, list.Tasks().size() ) );
    m_gauge->SetValue( list.CountDone() );

    updateGlow( task && task->id == m_readyTask );

    wxString page = buildPage();

    if( page != m_shownPage )
    {
        m_shownPage = page;
        m_page->Freeze();
        m_page->SetPage( page );

        if( page.Contains( wxS( "name=\"now\"" ) ) )
            m_page->ScrollToAnchor( wxS( "now" ) );

        m_page->Thaw();
    }
}


wxString CLAUDE_STEPS_PANEL::buildPage() const
{
    const wxColour window = wxSystemSettings::GetColour( wxSYS_COLOUR_WINDOW );
    const wxColour text = wxSystemSettings::GetColour( wxSYS_COLOUR_WINDOWTEXT );
    const bool     dark = window.GetLuminance() < 0.5;

    auto mix =
            []( const wxColour& aBase, const wxColour& aOver, double aAmount )
            {
                auto channel =
                        [&]( int aFrom, int aTo )
                        {
                            return static_cast<unsigned char>( aFrom + ( aTo - aFrom ) * aAmount );
                        };

                return wxColour( channel( aBase.Red(), aOver.Red() ),
                                 channel( aBase.Green(), aOver.Green() ),
                                 channel( aBase.Blue(), aOver.Blue() ) )
                        .GetAsString( wxC2S_HTML_SYNTAX );
            };

    const wxString nowColour = mix( window, wxColour( 255, 176, 0 ), 0.22 );
    const wxString quiet = mix( window, text, 0.55 );
    const wxString green = dark ? wxS( "#7bc88f" ) : wxS( "#1e7b3c" );
    const wxString red = dark ? wxS( "#ff9a8a" ) : wxS( "#b3261e" );

    const CLAUDE_TASK_LIST& list = m_session->Tasks();
    const CLAUDE_TASK*      current = list.Current();

    if( list.IsEmpty() )
    {
        return wxString::Format( wxS( "<html><body><font color=\"%s\">%s</font></body></html>" ),
                                 quiet,
                                 EscapeHTML( _( "No steps yet. Plan in the chat below. When you "
                                                "agree with the parts, press Proceed." ) ) );
    }

    auto line =
            []( const wxString& aColour, const wxString& aText )
            {
                return wxString::Format( wxS( "<font color=\"%s\">%s</font>" ), aColour,
                                         EscapeHTML( aText ) );
            };

    wxString html = wxS( "<html><body>" );

    if( !current )
        html += wxS( "<p><b>" ) + line( green, _( "All steps are finished." ) ) + wxS( "</b></p>" );
    else if( current->state == CLAUDE_TASK::STATE::SKIPPED )
        html += line( quiet, _( "Now finish the steps that you skipped." ) ) + wxS( "<br>" );

    html += wxS( "<table width=\"100%\" cellpadding=\"3\" cellspacing=\"0\">" );

    int number = 0;

    for( const CLAUDE_TASK& task : list.Tasks() )
    {
        wxString title = wxString::Format( wxS( "%d. %s" ), ++number, task.title );

        if( &task == current )
        {
            wxString body = wxS( "<a name=\"now\"></a><b>" ) + EscapeHTML( title ) + wxS( "</b>" );

            if( !task.help.IsEmpty() )
                body += wxS( "<br>" ) + EscapeHTML( task.help );

            if( task.id == m_readyTask )
                body += wxS( "<br>" ) + line( green, _( "Looks right. Press Ctrl+S." ) );
            else if( !m_session->Problem().IsEmpty() )
                body += wxS( "<br>" ) + line( red, m_session->Problem() );

            html += wxString::Format( wxS( "<tr bgcolor=\"%s\"><td width=\"16\" valign=\"top\">"
                                           "<b>&#9658;</b></td><td>%s</td></tr>" ),
                                      nowColour, body );
            continue;
        }

        wxString mark = wxS( "&#8226;" );
        wxString colour = quiet;

        if( task.state == CLAUDE_TASK::STATE::DONE )
        {
            mark = wxS( "&#10003;" );
            colour = green;
        }
        else if( task.state == CLAUDE_TASK::STATE::SKIPPED )
        {
            title += wxS( " " ) + _( "(skipped)" );
        }

        html += wxString::Format( wxS( "<tr><td width=\"16\" valign=\"top\"><font color=\"%s\">%s"
                                       "</font></td><td>%s</td></tr>" ),
                                  colour, mark, line( colour, title ) );
    }

    return html + wxS( "</table></body></html>" );
}
