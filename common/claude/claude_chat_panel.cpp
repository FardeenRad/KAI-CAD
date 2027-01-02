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

#include <claude/claude_chat_panel.h>

#include <claude/claude_session.h>
#include <claude/claude_steps_panel.h>
#include <markdown2html_safe.h>
#include <string_utils.h>
#include <widgets/html_window.h>

#include <wx/button.h>
#include <wx/intl.h>
#include <wx/settings.h>
#include <wx/sizer.h>
#include <wx/splitter.h>
#include <wx/stattext.h>
#include <wx/textctrl.h>
#include <wx/utils.h>

static const wxString INSTALL_URL = wxS( "https://code.claude.com/docs/en/setup" );


CLAUDE_CHAT_PANEL::CLAUDE_CHAT_PANEL( wxWindow* aParent, CLAUDE_HOST aHost ) :
        wxPanel( aParent ),
        m_host( std::move( aHost ) ),
        m_sashMoved( false ),
        m_scrollToEnd( false )
{
    m_splitter = new wxSplitterWindow( this, wxID_ANY, wxDefaultPosition, wxDefaultSize,
                                       wxSP_LIVE_UPDATE | wxSP_NOBORDER );

    wxPanel* chat = new wxPanel( m_splitter );

    m_steps = new CLAUDE_STEPS_PANEL( m_splitter, m_host );

    wxBoxSizer* mainSizer = new wxBoxSizer( wxVERTICAL );
    wxBoxSizer* topSizer = new wxBoxSizer( wxHORIZONTAL );
    wxBoxSizer* inputSizer = new wxBoxSizer( wxHORIZONTAL );
    const int   gap = FromDIP( 4 );

    m_status = new wxStaticText( chat, wxID_ANY, wxEmptyString, wxDefaultPosition, wxDefaultSize,
                                 wxST_ELLIPSIZE_END );
    m_signIn = new wxButton( chat, wxID_ANY, _( "Sign in" ) );
    m_newChat = new wxButton( chat, wxID_ANY, _( "New chat" ) );

    topSizer->Add( m_status, 1, wxALIGN_CENTER_VERTICAL | wxLEFT, gap );
    topSizer->Add( m_signIn, 0, wxLEFT, gap );
    topSizer->Add( m_newChat, 0, wxLEFT, gap );

    m_page = new HTML_WINDOW( chat, wxID_ANY, wxDefaultPosition, wxDefaultSize,
                              wxHW_SCROLLBAR_AUTO );
    m_page->SetBorders( gap );

    m_input = new wxTextCtrl( chat, wxID_ANY, wxEmptyString, wxDefaultPosition,
                              FromDIP( wxSize( -1, 56 ) ), wxTE_MULTILINE );
    m_input->SetHint( _( "Ask Claude..." ) );
    m_send = new wxButton( chat, wxID_ANY, _( "Send" ), wxDefaultPosition,
                           FromDIP( wxSize( 60, -1 ) ) );

    inputSizer->Add( m_input, 1, wxEXPAND );
    inputSizer->Add( m_send, 0, wxEXPAND | wxLEFT, gap );

    mainSizer->Add( topSizer, 0, wxEXPAND | wxALL, gap );
    mainSizer->Add( m_page, 1, wxEXPAND );
    mainSizer->Add( inputSizer, 0, wxEXPAND | wxALL, gap );
    chat->SetSizer( mainSizer );

    m_splitter->SetMinimumPaneSize( FromDIP( 110 ) );
    m_splitter->SplitHorizontally( m_steps, chat, FromDIP( 150 ) );

    wxBoxSizer* outerSizer = new wxBoxSizer( wxVERTICAL );
    outerSizer->Add( m_splitter, 1, wxEXPAND );
    SetSizer( outerSizer );

    m_splitter->Bind( wxEVT_SIZE,
                      [this]( wxSizeEvent& aEvent )
                      {
                          aEvent.Skip();
                          CallAfter( &CLAUDE_CHAT_PANEL::fitSteps );
                      } );

    m_splitter->Bind( wxEVT_SPLITTER_SASH_POS_CHANGING,
                      [this]( wxSplitterEvent& aEvent )
                      {
                          aEvent.Skip();
                          m_sashMoved = true;
                      } );

    // The new size takes effect later, and only then the scroll range is right.
    m_page->Bind( wxEVT_SIZE,
                  [this]( wxSizeEvent& aEvent )
                  {
                      aEvent.Skip();

                      if( !m_scrollToEnd )
                          return;

                      CallAfter(
                              [this]()
                              {
                                  m_page->Scroll( 0, m_page->GetScrollRange( wxVERTICAL ) );
                                  m_scrollToEnd = false;
                              } );
                  } );

    // Wait until the change is complete, and check only once for many changes.
    m_changeTimer.Bind( wxEVT_TIMER,
                        [this]( wxTimerEvent& )
                        {
                            m_steps->DocumentChanged();
                        } );

    m_signIn->Bind( wxEVT_BUTTON,
                    [this]( wxCommandEvent& )
                    {
                        if( m_session->Account() == CLAUDE_SESSION::ACCOUNT::NOT_INSTALLED )
                        {
                            wxLaunchDefaultBrowser( INSTALL_URL );
                            m_session->CheckAccount();
                        }
                        else
                        {
                            m_session->SignIn();
                        }
                    } );

    m_newChat->Bind( wxEVT_BUTTON,
                     [this]( wxCommandEvent& )
                     {
                         m_session->Clear();
                         m_input->SetFocus();
                     } );

    m_send->Bind( wxEVT_BUTTON,
                  [this]( wxCommandEvent& )
                  {
                      if( m_session->IsBusy() )
                          m_session->Stop();
                      else
                          onSend();
                  } );

    m_input->Bind( wxEVT_CHAR_HOOK, &CLAUDE_CHAT_PANEL::onInputKey, this );
    m_page->Bind( wxEVT_HTML_LINK_CLICKED, &CLAUDE_CHAT_PANEL::onLink, this );
    Bind( wxEVT_SYS_COLOUR_CHANGED, &CLAUDE_CHAT_PANEL::onThemeChanged, this );

    SetProject( wxEmptyString );
}


CLAUDE_CHAT_PANEL::~CLAUDE_CHAT_PANEL()
{
    m_session->RemoveListener( this );
}


void CLAUDE_CHAT_PANEL::SetProject( const wxString& aProjectPath )
{
    std::shared_ptr<CLAUDE_SESSION> session = CLAUDE_SESSION::Get( aProjectPath );

    if( session == m_session )
        return;

    if( m_session )
        m_session->RemoveListener( this );

    m_session = session;
    m_steps->SetSession( session );
    m_session->AddListener( this,
                            [this]()
                            {
                                refresh();
                            } );
    refresh();
}


void CLAUDE_CHAT_PANEL::DocumentSaved()
{
    m_changeTimer.Stop();
    m_steps->DocumentSaved();
}


const CLAUDE_TASK_LIST& CLAUDE_CHAT_PANEL::Plan() const
{
    return m_session->Tasks();
}


void CLAUDE_CHAT_PANEL::ErcFinished()
{
    const CLAUDE_TASK* task = m_session->Tasks().Current();

    if( task && task->check == CLAUDE_TASK::CHECK::ERC )
        DocumentSaved();
}


void CLAUDE_CHAT_PANEL::DocumentChanged()
{
    if( m_session->Tasks().Current() )
        m_changeTimer.StartOnce( 250 );
}


void CLAUDE_CHAT_PANEL::onInputKey( wxKeyEvent& aEvent )
{
    bool enter = aEvent.GetKeyCode() == WXK_RETURN || aEvent.GetKeyCode() == WXK_NUMPAD_ENTER;

    if( enter && !aEvent.HasAnyModifiers() )
        onSend();
    else
        aEvent.Skip();
}


void CLAUDE_CHAT_PANEL::onSend()
{
    // Keep the text when it cannot be sent, so that the user does not have to type it again.
    if( m_session->Send( m_input->GetValue(), m_host.context ? m_host.context() : wxString() ) )
        m_input->Clear();

    m_input->SetFocus();
}


void CLAUDE_CHAT_PANEL::onLink( wxHtmlLinkEvent& aEvent )
{
    wxString href = aEvent.GetLinkInfo().GetHref();

    // The text comes from a model that reads web pages.  Never open a file or a program from it.
    if( href.StartsWith( wxS( "https://" ) ) || href.StartsWith( wxS( "http://" ) ) )
        wxLaunchDefaultBrowser( href );
}


void CLAUDE_CHAT_PANEL::onThemeChanged( wxSysColourChangedEvent& aEvent )
{
    refresh();
    aEvent.Skip();
}


void CLAUDE_CHAT_PANEL::fitSteps()
{
    const int height = m_splitter->GetClientSize().y;

    if( m_sashMoved || height < 2 * m_splitter->GetMinimumPaneSize() )
        return;

    const int wanted = std::min( m_steps->WantedHeight(), height * 9 / 20 );
    const int position = std::max( wanted, m_splitter->GetMinimumPaneSize() );

    if( position != m_splitter->GetSashPosition() )
    {
        m_scrollToEnd = isAtEnd();
        m_splitter->SetSashPosition( position );
    }
}


bool CLAUDE_CHAT_PANEL::isAtEnd() const
{
    if( m_scrollToEnd )
        return true;

    int unit = 0;
    int height = 0;

    m_page->GetScrollPixelsPerUnit( nullptr, &unit );
    m_page->GetVirtualSize( nullptr, &height );

    return m_page->GetScrollPos( wxVERTICAL ) * unit + m_page->GetClientSize().y
           >= height - FromDIP( 40 );
}


void CLAUDE_CHAT_PANEL::refresh()
{
    using ACCOUNT = CLAUDE_SESSION::ACCOUNT;

    const ACCOUNT account = m_session->Account();
    wxString      status;

    switch( account )
    {
    case ACCOUNT::UNKNOWN:       status = _( "Checking sign-in..." );      break;
    case ACCOUNT::NOT_INSTALLED: status = _( "Claude Code not found" );    break;
    case ACCOUNT::SIGNED_OUT:    status = _( "Not signed in" );            break;
    case ACCOUNT::SIGNED_IN:     status = _( "Signed in" );                break;
    }

    if( m_session->IsSigningIn() )
        status = _( "Finish the sign-in in your browser" );

    if( m_status->GetLabel() != status )
        m_status->SetLabel( status );

    bool needsAccount = account == ACCOUNT::NOT_INSTALLED || account == ACCOUNT::SIGNED_OUT;

    m_signIn->SetLabel( account == ACCOUNT::NOT_INSTALLED ? _( "Get Claude Code" )
                                                          : _( "Sign in" ) );
    m_signIn->Show( needsAccount );
    m_signIn->Enable( !m_session->IsSigningIn() );
    m_newChat->Show( !needsAccount );
    m_newChat->Enable( !m_session->Messages().empty() );
    m_send->SetLabel( m_session->IsBusy() ? _( "Stop" ) : _( "Send" ) );
    m_send->Enable( !needsAccount );
    m_status->GetParent()->Layout();

    bool atEnd = isAtEnd();

    m_steps->Update();
    fitSteps();

    wxString page = buildPage();

    if( page == m_shownPage )
        return;

    m_shownPage = page;

    // Follow the answer, unless the user has scrolled up to read something.
    int y = m_page->GetScrollPos( wxVERTICAL );

    m_page->Freeze();
    m_page->SetPage( page );
    m_page->Scroll( 0, atEnd ? m_page->GetScrollRange( wxVERTICAL ) : y );
    m_page->Thaw();
}


wxString CLAUDE_CHAT_PANEL::buildPage() const
{
    const wxColour window = wxSystemSettings::GetColour( wxSYS_COLOUR_WINDOW );
    const wxColour accent = wxSystemSettings::GetColour( wxSYS_COLOUR_HIGHLIGHT );
    const wxColour text = wxSystemSettings::GetColour( wxSYS_COLOUR_WINDOWTEXT );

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
                                 channel( aBase.Blue(), aOver.Blue() ) );
            };

    const wxString userColour = mix( window, accent, 0.25 ).GetAsString( wxC2S_HTML_SYNTAX );
    const wxString claudeColour = mix( window, text, 0.07 ).GetAsString( wxC2S_HTML_SYNTAX );
    const wxString quietColour = mix( window, text, 0.60 ).GetAsString( wxC2S_HTML_SYNTAX );

    auto bubble =
            []( const wxString& aColour, const wxString& aHtml, bool aRight )
            {
                wxString gap = wxS( "<td width=\"10%\"></td>" );
                wxString cell = wxString::Format( wxS( "<td bgcolor=\"%s\">%s</td>" ), aColour,
                                                  aHtml );

                return wxS( "<table width=\"100%\" cellpadding=\"6\" cellspacing=\"2\"><tr>" )
                       + ( aRight ? gap + cell : cell ) + wxS( "</tr></table>" );
            };

    auto plain =
            []( const wxString& aText )
            {
                wxString html = EscapeHTML( aText );
                html.Replace( wxS( "\n" ), wxS( "<br>" ) );
                return html;
            };

    wxString html = wxS( "<html><body>" );

    if( m_session->Account() == CLAUDE_SESSION::ACCOUNT::NOT_INSTALLED )
    {
        html += wxS( "<p>" )
                + plain( _( "The chat needs Claude Code on this computer. Install it, then come "
                            "back and sign in." ) )
                + wxS( "</p>" );
    }
    else if( m_session->Messages().empty() )
    {
        html += wxString::Format( wxS( "<p><font color=\"%s\">%s</font></p>" ), quietColour,
                                  plain( _( "Tell Claude what you want to build, such as: "
                                            "\"I need 5 V at 2 A from a 24 V battery.\"" ) ) );
    }

    for( const CLAUDE_MESSAGE& message : m_session->Messages() )
    {
        switch( message.role )
        {
        case CLAUDE_MESSAGE::ROLE::USER:
            html += bubble( userColour, plain( message.text ), true );
            break;

        case CLAUDE_MESSAGE::ROLE::CLAUDE:
        {
            wxString body;
            ConvertUntrustedMarkdown2Html( CLAUDE_TASK_LIST::RemoveBlocks( message.text ), body );
            body.Replace( wxS( "<table>" ),
                          wxS( "<table border=\"1\" cellspacing=\"0\" cellpadding=\"3\">" ) );
            html += bubble( claudeColour, body, false );
            break;
        }

        case CLAUDE_MESSAGE::ROLE::INFO:
            html += wxString::Format( wxS( "<p><font color=\"%s\"><i>%s</i></font></p>" ),
                                      quietColour, plain( message.text ) );
            break;
        }
    }

    if( m_session->IsBusy() && !m_session->Activity().IsEmpty() )
    {
        html += wxString::Format( wxS( "<p><font color=\"%s\"><i>%s</i></font></p>" ), quietColour,
                                  plain( m_session->Activity() ) );
    }

    return html + wxS( "</body></html>" );
}
