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


#include <widgets/soft_glow.h>

#include <cmath>

#include <wx/dc.h>
#include <wx/settings.h>
#include <wx/window.h>

static const int STEP_MS = 90;
static const int STEPS = 20; // One pulse takes 1.8 seconds


SOFT_GLOW::SOFT_GLOW( std::function<void()> aRefresh ) :
        m_refresh( std::move( aRefresh ) ),
        m_step( 0 )
{
}


void SOFT_GLOW::Show( bool aShow )
{
    if( aShow == IsRunning() )
        return;

    m_step = 0;

    if( aShow )
        Start( STEP_MS );
    else
        Stop();

    m_refresh();
}


void SOFT_GLOW::Notify()
{
    m_step = ( m_step + 1 ) % STEPS;
    m_refresh();
}


void SOFT_GLOW::Draw( wxDC& aDc, wxWindow* aWindow, const wxRect& aRect ) const
{
    const wxColour light( 255, 176, 0 );
    const wxColour base = wxSystemSettings::GetColour( wxSYS_COLOUR_BTNFACE );
    const double   pulse = 0.5 - 0.5 * std::cos( 2.0 * M_PI * m_step / STEPS );
    const int      rings = aWindow->FromDIP( 4 );

    auto blend =
            [&]( double aAmount )
            {
                auto channel =
                        [&]( int aFrom, int aTo )
                        {
                            return static_cast<unsigned char>( aFrom + ( aTo - aFrom ) * aAmount );
                        };

                return wxColour( channel( base.Red(), light.Red() ),
                                 channel( base.Green(), light.Green() ),
                                 channel( base.Blue(), light.Blue() ) );
            };

    aDc.SetBrush( *wxTRANSPARENT_BRUSH );

    // Strong at the edge and fading towards the icon.  Never fully dark, so it is easy to find.
    for( int ring = 0; ring < rings; ++ring )
    {
        double strength = ( 0.6 + 0.4 * pulse ) * ( 1.0 - ring / (double) rings );
        wxRect rect = aRect;

        rect.Deflate( ring );
        aDc.SetPen( wxPen( blend( strength ) ) );
        aDc.DrawRoundedRectangle( rect, aWindow->FromDIP( 3 ) );
    }
}
