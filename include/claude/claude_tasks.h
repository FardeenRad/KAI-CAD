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


#ifndef CLAUDE_TASKS_H
#define CLAUDE_TASKS_H

#include <string>
#include <vector>

#include <kicommon.h>
#include <nlohmann/json_fwd.hpp>
#include <wx/string.h>

/// One step of the plan that Claude and the user made.
struct KICOMMON_API CLAUDE_TASK
{
    enum class STATE
    {
        TODO,
        DONE,
        SKIPPED ///< Comes back after all other tasks
    };

    /// How KiCad finds out that the task is finished.
    enum class CHECK
    {
        ASK,       ///< Claude looks at it when the user presses Proceed
        WINDOW,    ///< An editor is open
        SYMBOL,    ///< A symbol is in the schematic
        CONNECTED, ///< Pins are connected
        ERC        ///< The electrical rules check ran and found no errors
    };

    /// True if both tasks ask for the same thing, so that a finished one can stay finished.
    bool SameWork( const CLAUDE_TASK& aOther ) const;

    wxString id;
    wxString title;
    wxString help;   ///< One short sentence on what to do
    wxString button; ///< Name of the KiCad button to light up, or empty
    STATE    state = STATE::TODO;
    CHECK    check = CHECK::ASK;

    wxString window; ///< WINDOW: "schematic"
    wxString ref;    ///< SYMBOL: reference, such as U1
    wxString value;  ///< SYMBOL: value, or empty to accept any
    wxString symbol; ///< SYMBOL: library name, such as Device:R, or empty to accept any

    /// CONNECTED: each entry lists pins ("U1.3") and net names ("GND") that are one net.
    std::vector<std::vector<wxString>> nets;
};


/// What a window found out about a task.
struct KICOMMON_API CLAUDE_CHECK_RESULT
{
    enum class KIND
    {
        PASSED,
        NOT_YET,      ///< The user has not done it yet
        WRONG,        ///< It is done, but not correctly
        OTHER_WINDOW, ///< This window can't check it
        ASK_CLAUDE
    };

    KIND     kind = KIND::ASK_CLAUDE;
    wxString reason;
};


/**
 * The plan: an ordered list of tasks.  Only the first open task can be worked on.  When no open
 * task is left, the skipped ones come back.
 */
class KICOMMON_API CLAUDE_TASK_LIST
{
public:
    const std::vector<CLAUDE_TASK>& Tasks() const { return m_tasks; }
    bool                            IsEmpty() const { return m_tasks.empty(); }

    /// The task to do now, or nullptr when everything is finished.
    const CLAUDE_TASK* Current() const;

    /// The task after the current one, or nullptr.
    const CLAUDE_TASK* Next() const;

    bool AllDone() const { return !m_tasks.empty() && !Current(); }

    int CountDone() const;

    void FinishCurrent();

    /// @return false if the current task can't be skipped (again).
    bool SkipCurrent();

    /// Open a finished task again, because its result is gone.
    void Reopen( const wxString& aId );

    /**
     * Take over a list that Claude wrote.  Finished and skipped tasks that are in both lists keep
     * their state.
     *
     * @return false if it is not a valid list.  The old list then stays.
     */
    bool Replace( const nlohmann::json& aData );

    void           Load( const nlohmann::json& aData );
    nlohmann::json Save() const;

    /// Take the blocks that are meant for KiCad out of an answer, also an unfinished one.
    static wxString RemoveBlocks( const wxString& aText );

    /// Get the content of the last complete block with this name.  Empty if there is none.
    static std::string FindBlock( const wxString& aText, const wxString& aName );

private:
    int currentIndex() const;

    std::vector<CLAUDE_TASK> m_tasks;
};

#endif // CLAUDE_TASKS_H
