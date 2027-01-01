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


#ifndef SOFT_GLOW_H
#define SOFT_GLOW_H

#include <functional>

#include <kicommon.h>
#include <wx/gdicmn.h>
#include <wx/timer.h>

class wxDC;
class wxWindow;

/**
 * A soft pulsing light around a button, which shows the user what to press next.
 */
class KICOMMON_API SOFT_GLOW : public wxTimer
{
public:
    /// @param aRefresh redraws the button.
    explicit SOFT_GLOW( std::function<void()> aRefresh );

    void Show( bool aShow );
    bool IsShown() const { return IsRunning(); }

    /// Draw the light just inside \a aRect.
    void Draw( wxDC& aDc, wxWindow* aWindow, const wxRect& aRect ) const;

    void Notify() override;

private:
    std::function<void()> m_refresh;
    int                   m_step;
};

#endif // SOFT_GLOW_H
