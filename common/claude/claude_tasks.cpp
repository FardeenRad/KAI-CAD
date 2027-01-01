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


#include <claude/claude_tasks.h>

#include <algorithm>
#include <set>

#include <nlohmann/json.hpp>

static const size_t MAX_TASKS = 100;
static const size_t MAX_TEXT = 300;
static const size_t MAX_PINS = 200;

static const wxString BLOCK_START = wxS( "```kicad-" );
static const wxString BLOCK_END = wxS( "```" );


static wxString textOf( const nlohmann::json& aObject, const char* aKey )
{
    auto it = aObject.find( aKey );

    if( it == aObject.end() || !it->is_string() )
        return wxEmptyString;

    wxString text = wxString::FromUTF8( it->get<std::string>() ).Strip( wxString::both );
    text.Replace( wxS( "\n" ), wxS( " " ) );
    return text.Left( MAX_TEXT );
}


static const std::vector<std::pair<CLAUDE_TASK::CHECK, const char*>> CHECK_NAMES = {
    { CLAUDE_TASK::CHECK::ASK, "ask" },
    { CLAUDE_TASK::CHECK::WINDOW, "window" },
    { CLAUDE_TASK::CHECK::SYMBOL, "symbol" },
    { CLAUDE_TASK::CHECK::CONNECTED, "connected" },
    { CLAUDE_TASK::CHECK::ERC, "erc" }
};


bool CLAUDE_TASK::SameWork( const CLAUDE_TASK& aOther ) const
{
    return id == aOther.id && check == aOther.check && window == aOther.window && ref == aOther.ref
           && value == aOther.value && symbol == aOther.symbol && nets == aOther.nets
           && ( check != CHECK::ASK || title == aOther.title );
}


static bool parseTask( const nlohmann::json& aEntry, CLAUDE_TASK& aTask )
{
    if( !aEntry.is_object() )
        return false;

    aTask.id = textOf( aEntry, "id" );
    aTask.title = textOf( aEntry, "title" );
    aTask.help = textOf( aEntry, "help" );
    aTask.button = textOf( aEntry, "button" );

    if( aTask.id.IsEmpty() || aTask.title.IsEmpty() )
        return false;

    auto check = aEntry.find( "check" );

    if( check == aEntry.end() || !check->is_object() )
        return true;

    wxString type = textOf( *check, "type" );

    for( const auto& [kind, name] : CHECK_NAMES )
    {
        if( type == name )
            aTask.check = kind;
    }

    aTask.window = textOf( *check, "window" );
    aTask.ref = textOf( *check, "ref" );
    aTask.value = textOf( *check, "value" );
    aTask.symbol = textOf( *check, "symbol" );

    auto nets = check->find( "nets" );

    if( nets != check->end() && nets->is_array() )
    {
        size_t count = 0;

        for( const nlohmann::json& net : *nets )
        {
            std::vector<wxString> pins;

            if( !net.is_array() )
                return false;

            for( const nlohmann::json& pin : net )
            {
                if( !pin.is_string() || ++count > MAX_PINS )
                    return false;

                pins.push_back( wxString::FromUTF8( pin.get<std::string>() ).Left( MAX_TEXT ) );
            }

            if( pins.size() >= 2 )
                aTask.nets.push_back( pins );
        }
    }

    // A check without anything to check would always pass.
    if( ( aTask.check == CLAUDE_TASK::CHECK::SYMBOL && aTask.ref.IsEmpty() )
        || ( aTask.check == CLAUDE_TASK::CHECK::CONNECTED && aTask.nets.empty() )
        || ( aTask.check == CLAUDE_TASK::CHECK::WINDOW && aTask.window != wxS( "schematic" ) ) )
    {
        aTask.check = CLAUDE_TASK::CHECK::ASK;
    }

    return true;
}


int CLAUDE_TASK_LIST::currentIndex() const
{
    for( CLAUDE_TASK::STATE state : { CLAUDE_TASK::STATE::TODO, CLAUDE_TASK::STATE::SKIPPED } )
    {
        for( size_t ii = 0; ii < m_tasks.size(); ++ii )
        {
            if( m_tasks[ii].state == state )
                return (int) ii;
        }
    }

    return -1;
}


const CLAUDE_TASK* CLAUDE_TASK_LIST::Current() const
{
    int index = currentIndex();
    return index < 0 ? nullptr : &m_tasks[index];
}


const CLAUDE_TASK* CLAUDE_TASK_LIST::Next() const
{
    int index = currentIndex();

    if( index < 0 )
        return nullptr;

    for( CLAUDE_TASK::STATE state : { CLAUDE_TASK::STATE::TODO, CLAUDE_TASK::STATE::SKIPPED } )
    {
        for( size_t ii = 0; ii < m_tasks.size(); ++ii )
        {
            if( (int) ii != index && m_tasks[ii].state == state )
                return &m_tasks[ii];
        }
    }

    return nullptr;
}


int CLAUDE_TASK_LIST::CountDone() const
{
    return (int) std::count_if( m_tasks.begin(), m_tasks.end(),
                                []( const CLAUDE_TASK& aTask )
                                {
                                    return aTask.state == CLAUDE_TASK::STATE::DONE;
                                } );
}


void CLAUDE_TASK_LIST::FinishCurrent()
{
    int index = currentIndex();

    if( index >= 0 )
        m_tasks[index].state = CLAUDE_TASK::STATE::DONE;
}


void CLAUDE_TASK_LIST::Reopen( const wxString& aId )
{
    for( CLAUDE_TASK& task : m_tasks )
    {
        if( task.id == aId && task.state == CLAUDE_TASK::STATE::DONE )
            task.state = CLAUDE_TASK::STATE::TODO;
    }
}


bool CLAUDE_TASK_LIST::SkipCurrent()
{
    int index = currentIndex();

    if( index < 0 || m_tasks[index].state != CLAUDE_TASK::STATE::TODO )
        return false;

    m_tasks[index].state = CLAUDE_TASK::STATE::SKIPPED;
    return true;
}


bool CLAUDE_TASK_LIST::Replace( const nlohmann::json& aData )
{
    if( !aData.is_object() || !aData.contains( "tasks" ) || !aData["tasks"].is_array()
        || aData["tasks"].size() > MAX_TASKS )
    {
        return false;
    }

    std::vector<CLAUDE_TASK> tasks;
    std::set<wxString>       ids;

    for( const nlohmann::json& entry : aData["tasks"] )
    {
        CLAUDE_TASK task;

        if( !parseTask( entry, task ) || !ids.insert( task.id ).second )
            return false;

        for( const CLAUDE_TASK& old : m_tasks )
        {
            if( old.SameWork( task ) )
                task.state = old.state;
        }

        tasks.push_back( task );
    }

    m_tasks = std::move( tasks );
    return true;
}


void CLAUDE_TASK_LIST::Load( const nlohmann::json& aData )
{
    m_tasks.clear();

    if( !Replace( aData ) )
        return;

    for( size_t ii = 0; ii < m_tasks.size(); ++ii )
    {
        wxString state = textOf( aData["tasks"][ii], "state" );

        if( state == wxS( "done" ) )
            m_tasks[ii].state = CLAUDE_TASK::STATE::DONE;
        else if( state == wxS( "skipped" ) )
            m_tasks[ii].state = CLAUDE_TASK::STATE::SKIPPED;
    }
}


nlohmann::json CLAUDE_TASK_LIST::Save() const
{
    nlohmann::json list = nlohmann::json::array();

    for( const CLAUDE_TASK& task : m_tasks )
    {
        nlohmann::json entry = { { "id", task.id.utf8_string() },
                                 { "title", task.title.utf8_string() } };
        nlohmann::json check;

        auto put =
                []( nlohmann::json& aObject, const char* aKey, const wxString& aText )
                {
                    if( !aText.IsEmpty() )
                        aObject[aKey] = aText.utf8_string();
                };

        put( entry, "help", task.help );
        put( entry, "button", task.button );

        for( const auto& [kind, name] : CHECK_NAMES )
        {
            if( task.check == kind )
                check["type"] = name;
        }

        put( check, "window", task.window );
        put( check, "ref", task.ref );
        put( check, "value", task.value );
        put( check, "symbol", task.symbol );

        for( const std::vector<wxString>& net : task.nets )
        {
            nlohmann::json pins = nlohmann::json::array();

            for( const wxString& pin : net )
                pins.push_back( pin.utf8_string() );

            check["nets"].push_back( pins );
        }

        entry["check"] = check;

        switch( task.state )
        {
        case CLAUDE_TASK::STATE::TODO:    entry["state"] = "todo";    break;
        case CLAUDE_TASK::STATE::DONE:    entry["state"] = "done";    break;
        case CLAUDE_TASK::STATE::SKIPPED: entry["state"] = "skipped"; break;
        }

        list.push_back( entry );
    }

    return { { "tasks", list } };
}


wxString CLAUDE_TASK_LIST::RemoveBlocks( const wxString& aText )
{
    wxString text = aText;

    for( size_t start = text.find( BLOCK_START ); start != wxString::npos;
         start = text.find( BLOCK_START, start ) )
    {
        size_t end = text.find( BLOCK_END, start + BLOCK_START.length() );

        if( end == wxString::npos )
            text.erase( start );
        else
            text.erase( start, end + BLOCK_END.length() - start );
    }

    // The start of a block that is still being written.
    for( size_t length = BLOCK_START.length() - 1; length >= BLOCK_END.length(); --length )
    {
        wxString start = wxS( "\n" ) + BLOCK_START.Left( length );

        if( length > BLOCK_END.length() && text.EndsWith( start ) )
            return text.Left( text.length() - start.length() );
    }

    return text;
}


std::string CLAUDE_TASK_LIST::FindBlock( const wxString& aText, const wxString& aName )
{
    wxString head = wxS( "```" ) + aName;
    size_t   start = aText.rfind( head );

    if( start == wxString::npos )
        return std::string();

    start += head.length();
    size_t end = aText.find( BLOCK_END, start );

    if( end == wxString::npos )
        return std::string();

    return aText.substr( start, end - start ).utf8_string();
}
