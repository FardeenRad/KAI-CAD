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


#include "claude_task_check.h"

#include <map>
#include <set>

#include <sch_connection.h>
#include <sch_pin.h>
#include <sch_screen.h>
#include <sch_sheet_path.h>
#include <sch_symbol.h>
#include <schematic.h>

#include <wx/intl.h>

using KIND = CLAUDE_CHECK_RESULT::KIND;


/// Make values comparable: "4.7 µF", "4.7uF" and "4.7u" are the same.  "10m" and "10M" are not.
static wxString comparable( const wxString& aValue )
{
    wxString value = aValue;

    value.Replace( wxS( " " ), wxEmptyString );
    value.Replace( wxString( wxUniChar( 0x00B5 ) ), wxS( "u" ) );
    value.Replace( wxString( wxUniChar( 0x03BC ) ), wxS( "u" ) );
    value.Replace( wxString( wxUniChar( 0x2126 ) ), wxEmptyString );
    value.Replace( wxString( wxUniChar( 0x03A9 ) ), wxEmptyString );

    if( value.IsEmpty() || !wxIsdigit( value[0] ) )
        return value;

    // These prefixes have only one meaning, unlike m and M.
    for( const wxString& prefix : { wxS( "k" ), wxS( "u" ), wxS( "n" ), wxS( "p" ) } )
        value.Replace( prefix.Upper(), prefix );

    // A unit after a prefix adds nothing: 10k and 10kohm, 4.7u and 4.7uF.
    for( const wxString& unit : { wxS( "ohm" ), wxS( "Ohm" ), wxS( "F" ), wxS( "H" ) } )
    {
        wxString start;

        if( value.EndsWith( unit, &start ) && !start.IsEmpty() )
        {
            value = start;
            break;
        }
    }

    return value;
}


static bool sameValue( const wxString& aFirst, const wxString& aSecond )
{
    wxString first = comparable( aFirst );
    wxString second = comparable( aSecond );

    if( first == second )
        return true;

    // Part names differ only in case by accident.  For values, m and M are different things.
    return !first.IsEmpty() && !wxIsdigit( first[0] ) && first.CmpNoCase( second ) == 0;
}


static CLAUDE_CHECK_RESULT checkSymbol( const SCHEMATIC& aSchematic, const CLAUDE_TASK& aTask,
                                        const CLAUDE_TASK_LIST& aPlan )
{
    wxString           otherRef;
    std::set<wxString> plannedRefs;

    for( const CLAUDE_TASK& task : aPlan.Tasks() )
        plannedRefs.insert( task.ref );

    for( const SCH_SHEET_PATH& path : aSchematic.Hierarchy() )
    {
        for( SCH_ITEM* item : path.LastScreen()->Items().OfType( SCH_SYMBOL_T ) )
        {
            const SCH_SYMBOL* symbol = static_cast<const SCH_SYMBOL*>( item );
            const wxString    ref = symbol->GetRef( &path );
            const wxString    value = symbol->GetField( FIELD_T::VALUE )->GetShownText( &path, false );
            const wxString    library = symbol->GetLibId().Format().wx_str();
            const bool        valueFits = aTask.value.IsEmpty() || sameValue( value, aTask.value );
            const bool        symbolFits = aTask.symbol.IsEmpty() || library == aTask.symbol;

            if( ref != aTask.ref )
            {
                if( valueFits && symbolFits && !plannedRefs.count( ref )
                    && !( aTask.value.IsEmpty() && aTask.symbol.IsEmpty() ) )
                    otherRef = ref;

                continue;
            }

            if( !symbolFits )
            {
                return { KIND::WRONG,
                         wxString::Format( _( "%s uses the symbol %s. The plan needs %s." ), ref,
                                           library, aTask.symbol ) };
            }

            if( !valueFits )
            {
                return { KIND::WRONG,
                         wxString::Format( _( "%s has the value %s. The plan needs %s." ), ref, value,
                                           aTask.value ) };
            }

            return { KIND::PASSED, wxEmptyString };
        }
    }

    if( !otherRef.IsEmpty() )
    {
        return { KIND::NOT_YET,
                 wxString::Format( _( "%s is not there yet. If %s is this part, change its "
                                      "reference to %s." ),
                                   aTask.ref, otherRef, aTask.ref ) };
    }

    return { KIND::NOT_YET,
             wxString::Format( _( "%s is not in the schematic yet." ), aTask.ref ) };
}


static CLAUDE_CHECK_RESULT checkConnected( const SCHEMATIC& aSchematic, const CLAUDE_TASK& aTask )
{
    std::map<wxString, wxString> netOfPin; // "U1.3" to the full net name
    std::set<wxString>           refs;

    for( const SCH_SHEET_PATH& path : aSchematic.Hierarchy() )
    {
        for( SCH_ITEM* item : path.LastScreen()->Items().OfType( SCH_SYMBOL_T ) )
        {
            const SCH_SYMBOL* symbol = static_cast<const SCH_SYMBOL*>( item );
            const wxString    ref = symbol->GetRef( &path );

            refs.insert( ref );

            for( const SCH_PIN* pin : symbol->GetPins( &path ) )
            {
                const SCH_CONNECTION* connection = pin->Connection( &path );

                netOfPin[ref + wxS( "." ) + pin->GetNumber()] =
                        connection ? connection->Name() : wxString();
            }
        }
    }

    std::map<wxString, wxString> firstPinOfNet;

    for( const std::vector<wxString>& group : aTask.nets )
    {
        wxString net;
        wxString firstPin;

        for( const wxString& entry : group )
        {
            wxString name;

            // A net name such as GND or 3.3V, and not a pin.
            if( !netOfPin.count( entry ) && !refs.count( entry.BeforeFirst( '.' ) ) )
            {
                bool looksLikePin = entry.Contains( wxS( "." ) ) && !entry.IsEmpty()
                                    && wxIsalpha( entry[0] );

                if( looksLikePin )
                {
                    return { KIND::NOT_YET,
                             wxString::Format( _( "%s is not in the schematic yet." ),
                                               entry.BeforeFirst( '.' ) ) };
                }

                name = entry;
            }
            else if( !netOfPin.count( entry ) )
            {
                return { KIND::WRONG,
                         wxString::Format( _( "%s has no pin %s. Ask Claude to correct this step." ),
                                           entry.BeforeFirst( '.' ), entry.AfterFirst( '.' ) ) };
            }
            else
            {
                name = netOfPin[entry];
            }

            if( firstPin.IsEmpty() )
            {
                net = name;
                firstPin = entry;
                continue;
            }

            // Names of local labels have the sheet in front: "/VIN".
            bool same = !name.IsEmpty() && ( name == net || name == wxS( "/" ) + net
                                             || net == wxS( "/" ) + name );

            if( !same )
            {
                return { KIND::NOT_YET, wxString::Format( _( "%s and %s are not connected." ),
                                                          firstPin, entry ) };
            }

            if( netOfPin.count( entry ) )
                net = name;
        }

        auto [it, isNew] = firstPinOfNet.insert( { net, firstPin } );

        if( !isNew )
        {
            return { KIND::WRONG,
                     wxString::Format( _( "%s and %s are connected, but they must be separate." ),
                                       it->second, firstPin ) };
        }
    }

    return { KIND::PASSED, wxEmptyString };
}


CLAUDE_CHECK_RESULT CheckClaudeTask( const SCHEMATIC& aSchematic, const CLAUDE_TASK& aTask,
                                     const CLAUDE_TASK_LIST& aPlan )
{
    if( aTask.check == CLAUDE_TASK::CHECK::SYMBOL )
        return checkSymbol( aSchematic, aTask, aPlan );

    if( aTask.check == CLAUDE_TASK::CHECK::CONNECTED )
        return checkConnected( aSchematic, aTask );

    return { KIND::ASK_CLAUDE, wxEmptyString };
}
