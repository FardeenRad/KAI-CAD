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

#ifndef CLAUDE_SESSION_H
#define CLAUDE_SESSION_H

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include <claude/claude_tasks.h>
#include <kicommon.h>
#include <wx/event.h>
#include <wx/string.h>
#include <wx/timer.h>

class wxProcess;
class wxInputStream;

/// One entry of the conversation.
struct KICOMMON_API CLAUDE_MESSAGE
{
    enum class ROLE
    {
        USER,
        CLAUDE,
        INFO ///< Status or error text written by KiCad itself
    };

    ROLE     role = ROLE::INFO;
    wxString text;
};


/**
 * A conversation with Claude about one KiCad project.
 *
 * Talks to an unmodified Claude Code installed on this computer.  KiCad never sees the user's
 * credentials: Claude Code signs in by itself.
 *
 * All windows that have the same project open share one session, so the chat is the same in the
 * project window and in the schematic editor.  Must only be used from the GUI thread.
 */
class KICOMMON_API CLAUDE_SESSION : public wxEvtHandler
{
public:
    enum class ACCOUNT
    {
        UNKNOWN,       ///< Still checking
        NOT_INSTALLED, ///< Claude Code was not found
        SIGNED_OUT,
        SIGNED_IN
    };

    /// Get the session for a project folder.  Use an empty path when no project is open.
    static std::shared_ptr<CLAUDE_SESSION> Get( const wxString& aProjectPath );

    ~CLAUDE_SESSION() override;

    /**
     * Send a message to Claude.
     *
     * @param aText is what the user typed.
     * @param aContext describes what the user has open.  Claude sees it; the chat does not show it.
     * @return false if the message could not be sent.
     */
    bool Send( const wxString& aText, const wxString& aContext );

    /// Stop the answer that is being written.
    void Stop();

    /// Forget the conversation and start a new one.  The steps stay.
    void Clear();

    /// Open Claude Code's own sign-in.
    void SignIn();

    /// Ask Claude Code if the user is signed in.
    void CheckAccount();

    bool                               IsBusy() const { return m_chat != nullptr; }
    bool                               IsSigningIn() const { return m_signIn != nullptr; }
    ACCOUNT                            Account() const { return m_account; }
    const std::vector<CLAUDE_MESSAGE>& Messages() const { return m_messages; }

    /// What Claude is doing now, such as reading a file.  Empty when there is nothing to show.
    const wxString& Activity() const { return m_activity; }

    const CLAUDE_TASK_LIST& Tasks() const { return m_tasks; }

    /// What is still wrong with the current task.  Empty when there is nothing to show.
    const wxString& Problem() const { return m_problem; }

    /**
     * Handle what a window found out about the current task.
     *
     * @return true if the task is finished now, so that the next one is the current one.
     */
    bool HandleCheck( const CLAUDE_CHECK_RESULT& aResult );

    void SkipTask();

    /// A finished task is not correct any more.
    void ReopenTask( const wxString& aId, const wxString& aReason );

    void AddListener( void* aOwner, std::function<void()> aOnChange );
    void RemoveListener( void* aOwner );

    /// Full path of the Claude Code program, or empty if it was not found.
    static wxString FindClaudeCode();

private:
    class PROCESS;
    friend class PROCESS;

    explicit CLAUDE_SESSION( const wxString& aProjectPath );

    PROCESS* launch( const std::vector<wxString>& aArgs, bool aRedirect, long& aPid );
    void     kill( PROCESS*& aProcess, long aPid );

    void onTimer( wxTimerEvent& aEvent );
    void onProcessEnded( PROCESS* aProcess, int aStatus );

    void readChat();
    void handleLine( const std::string& aLine );
    void appendText( const wxString& aText );
    void addInfo( const wxString& aText );
    void readBlocks();
    void finishTask();
    void notify();

    void     load();
    void     save() const;
    wxString storagePath() const;
    wxString writeInstructions() const;

private:
    wxString                    m_projectPath;
    wxString                    m_sessionId;
    std::vector<CLAUDE_MESSAGE> m_messages;
    wxString                    m_activity;
    CLAUDE_TASK_LIST            m_tasks;
    wxString                    m_problem;
    ACCOUNT                     m_account;

    PROCESS*    m_chat;
    long        m_chatPid;
    std::string m_outBuffer;   ///< Incomplete last line of Claude Code's output
    std::string m_errBuffer;
    bool        m_answerOpen;  ///< The last message is an answer that is still growing
    bool        m_gotResult;
    bool        m_newBlock;    ///< The next text starts a new paragraph

    PROCESS* m_accountCheck;
    long     m_accountCheckPid;
    PROCESS* m_signIn;
    long     m_signInPid;

    wxTimer                                m_timer;
    std::map<void*, std::function<void()>> m_listeners;
};

#endif // CLAUDE_SESSION_H
