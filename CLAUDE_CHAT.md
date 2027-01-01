# KiCad with a built-in Claude chat

This is KiCad 10.0.9 with a chat box for Claude in the project window and in the Schematic Editor.

## What each person needs

1. This program. Download the zip file from the latest release, unzip it, and start `bin\kicad.exe`.
2. [Claude Code](https://code.claude.com/docs/en/setup) on the same computer, and a Claude account.
3. Press **Sign in** in the chat box. Claude Code opens its own sign-in. KiCad never sees the account.

Show or hide the chat with **View > Panels > Claude**.

## The steps panel

1. Plan in the chat: what you want to build, the calculations and the parts.
2. Press **Proceed**. Claude writes a list of small steps.
3. Press the glowing button, do the step, then press **Ctrl+S** or **Proceed**.
4. KiCad checks the step. If it is correct, it is ticked and the next button glows. If not, the panel
   says what is wrong, and the next steps stay locked.
5. **Skip** leaves a step for later. Skipped steps come back before the plan is finished.

KiCad checks parts, connections and the rules check by itself, without using Claude. Claude is only
asked about steps that need judgement.

## What Claude can do now

Claude can read the files of the open project and search the web. It has no tool that changes a
file or runs a command. Chats are saved on the computer, in KiCad's settings folder, and not in
the project.

## Build for Windows

Open **Actions > Windows build > Run workflow** on GitHub. A first build takes hours. Later builds
reuse the compile cache. If a build stops at the time limit, run it again and it goes on from there.

## Where the code is

| Part | Place |
|---|---|
| Conversation and connection to Claude Code | `common/claude/claude_session.cpp` |
| Chat box | `common/claude/claude_chat_panel.cpp` |
| Steps panel and its list | `common/claude/claude_steps_panel.cpp`, `common/claude/claude_tasks.cpp` |
| Check of a step in the schematic | `eeschema/claude_task_check.cpp` |
| Glowing buttons | `common/widgets/soft_glow.cpp` |
| Project window | `kicad/kicad_manager_frame.cpp` |
| Schematic Editor | `eeschema/sch_edit_frame.cpp` |
| Windows build | `.github/workflows/windows.yml`, `tools/claude/` |

## Licence

KiCad is under the GNU GPL version 3 or later, and so are these changes. Anyone who gets the
program must also be able to get this source code.
