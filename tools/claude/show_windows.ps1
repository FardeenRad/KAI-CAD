# Takes pictures of the chat panel in the packaged program. Uses a settings folder of its own,
# so that the questions of a first start do not cover the windows.
param( [string] $Folder, [string] $Demo, [string] $Pictures )

$ErrorActionPreference = 'Stop'
$python = ( Get-Command python.exe ).Source
$env:PATH = "$env:SystemRoot\System32;$env:SystemRoot;$env:ProgramFiles\Git\cmd"
New-Item -ItemType Directory -Force $Pictures | Out-Null

$work = Join-Path ( [System.IO.Path]::GetTempPath() ) 'claude check'
Remove-Item -Recurse -Force $work -ErrorAction Ignore
New-Item -ItemType Directory "$work\config", "$work\project" | Out-Null
Copy-Item -Recurse "$Demo\*" "$work\project"
$env:KICAD_CONFIG_HOME = "$work\config"

# Canvas type 2 draws without the graphics card, which test computers do not have.
$settings = '{"graphics":{"canvas_type":2},"do_not_show_again":{"data_collection_prompt":true,"update_check_prompt":true}}'
foreach( $place in "$work\config", "$work\config\10.0" )
{
    New-Item -ItemType Directory -Force $place | Out-Null
    Set-Content "$place\kicad_common.json" $settings
    Set-Content "$place\sym-lib-table" '(sym_lib_table (version 7))'
    Set-Content "$place\fp-lib-table" '(fp_lib_table (version 7))'
    Set-Content "$place\design-block-lib-table" '(design_block_lib_table (version 7))'
}

Add-Type -AssemblyName System.Windows.Forms, System.Drawing
Add-Type @'
using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using System.Text;

public static class Win
{
    public struct Rect { public int Left, Top, Right, Bottom; }
    delegate bool Visit( IntPtr window, IntPtr data );

    [DllImport( "user32.dll" )] static extern bool EnumWindows( Visit visit, IntPtr data );
    [DllImport( "user32.dll" )] static extern bool EnumChildWindows( IntPtr parent, Visit visit, IntPtr data );
    [DllImport( "user32.dll" )] static extern uint GetWindowThreadProcessId( IntPtr window, out uint id );
    [DllImport( "user32.dll" )] static extern bool IsWindowVisible( IntPtr window );
    [DllImport( "user32.dll", CharSet = CharSet.Unicode )] static extern int GetClassName( IntPtr window, StringBuilder text, int size );
    [DllImport( "user32.dll", CharSet = CharSet.Unicode )] static extern int GetWindowText( IntPtr window, StringBuilder text, int size );
    [DllImport( "user32.dll" )] static extern bool GetWindowRect( IntPtr window, out Rect rect );
    [DllImport( "user32.dll" )] public static extern bool ShowWindow( IntPtr window, int how );
    [DllImport( "user32.dll" )] public static extern bool SetForegroundWindow( IntPtr window );
    [DllImport( "user32.dll" )] static extern bool SetCursorPos( int x, int y );
    [DllImport( "user32.dll" )] static extern void mouse_event( uint what, int x, int y, uint data, IntPtr extra );

    static string Text( IntPtr window ) { var t = new StringBuilder( 256 ); GetWindowText( window, t, 256 ); return t.ToString(); }
    static string Class( IntPtr window ) { var t = new StringBuilder( 256 ); GetClassName( window, t, 256 ); return t.ToString(); }

    public static List<IntPtr> Tops( int process )
    {
        var found = new List<IntPtr>();
        EnumWindows( ( w, d ) => { uint id; GetWindowThreadProcessId( w, out id );
                                   if( id == process && IsWindowVisible( w ) ) found.Add( w ); return true; }, IntPtr.Zero );
        return found;
    }

    public static string Describe( IntPtr window ) { return Class( window ) + " | " + Text( window ); }

    // The largest visible control of a class, with a given text if there is one
    public static IntPtr Find( IntPtr top, string type, string text )
    {
        IntPtr best = IntPtr.Zero;
        long   size = 0;
        EnumChildWindows( top, ( w, d ) => {
            Rect r;
            if( IsWindowVisible( w ) && Class( w ) == type && ( text == null || Text( w ).Replace( "&", "" ) == text )
                && GetWindowRect( w, out r ) && (long) ( r.Right - r.Left ) * ( r.Bottom - r.Top ) > size )
            { best = w; size = (long) ( r.Right - r.Left ) * ( r.Bottom - r.Top ); }
            return true; }, IntPtr.Zero );
        return best;
    }

    public static void Click( IntPtr window )
    {
        Rect r;
        GetWindowRect( window, out r );
        SetCursorPos( ( r.Left + r.Right ) / 2, ( r.Top + r.Bottom ) / 2 );
        mouse_event( 2, 0, 0, 0, IntPtr.Zero );
        mouse_event( 4, 0, 0, 0, IntPtr.Zero );
    }
}
'@

try { Set-DisplayResolution -Width 1600 -Height 900 -Force } catch { "Screen size not changed: $_" }
( New-Object -ComObject Shell.Application ).MinimizeAll()

function Save-Picture( [string] $Name )
{
    $area = [System.Windows.Forms.Screen]::PrimaryScreen.Bounds
    $image = New-Object System.Drawing.Bitmap $area.Width, $area.Height
    [System.Drawing.Graphics]::FromImage( $image ).CopyFromScreen( 0, 0, 0, 0, $image.Size )
    $image.Save( "$Pictures\$Name.png" )
}

function Start-Kicad( [string] $Program, [string] $File )
{
    $script:process = Start-Process "$Folder\bin\$Program" -ArgumentList "`"$File`"" -PassThru
    $null = $process.Handle
    Start-Sleep -Seconds 35
    Assert-Running
    $script:tops = [Win]::Tops( $process.Id )
    $tops | ForEach-Object { "  window: $( [Win]::Describe( $_ ) )" } | Out-Host
    if( $tops | Where-Object { [Win]::Describe( $_ ) -match 'Error' } ) { throw 'KiCad shows an error' }
    $process.Refresh()
    $script:main = $process.MainWindowHandle
    $null = [Win]::ShowWindow( $main, 3 )
    $null = [Win]::SetForegroundWindow( $main )
    Start-Sleep -Seconds 4
}

function Assert-Running
{
    if( $process.HasExited ) { throw "KiCad closed by itself with code $( $process.ExitCode )" }
}

function Stop-Kicad
{
    Assert-Running
    Stop-Process -Id $process.Id -Force
    Start-Sleep -Seconds 2
}

function Send-Chat( [string] $Text )
{
    $box = [Win]::Find( $main, 'Edit', $null )
    if( $box -eq [IntPtr]::Zero ) { throw 'The chat box was not found' }
    [Win]::Click( $box )
    Start-Sleep -Milliseconds 500
    [System.Windows.Forms.SendKeys]::SendWait( "$Text{ENTER}" )
    Start-Sleep -Seconds 8
    Assert-Running
}

$project = "$work\project\ecc83-pp.kicad_pro"
$sheet = "$work\project\ecc83-pp.kicad_sch"
$failed = @()

function Invoke-Part( [string] $Name, [scriptblock] $Do )
{
    "== $Name"
    try { & $Do }
    catch { "FAILED: $_"; Save-Picture "$Name-failed"; $script:failed += $Name }
    if( $process -and -not $process.HasExited ) { Stop-Process -Id $process.Id -Force }
}

Invoke-Part '1-no-claude-code' {
    Start-Kicad 'kicad.exe' $project
    Save-Picture '1-no-claude-code'
    Stop-Kicad
}

Invoke-Part '2-stand-in' {
    Set-Content "$work\claude.cmd" "@`"$python`" `"$PSScriptRoot\stand_in\claude.py`" %*"
    $env:KICAD_CLAUDE_CODE = "$work\claude.cmd"
    Start-Kicad 'eeschema.exe' $sheet
    Save-Picture '2-schematic-editor'
    Send-Chat 'Make a 24 V to 5 V supply'
    Save-Picture '3-answer'
    Send-Chat 'Proceed.'
    Save-Picture '4-steps'
    Stop-Kicad
    Start-Kicad 'kicad.exe' $project
    Save-Picture '5-project-window'
    Stop-Kicad
}

Invoke-Part '6-real-claude-code' {
    $env:KICAD_CLAUDE_CODE = $null
    Invoke-RestMethod https://claude.ai/install.ps1 | Set-Content "$work\install.ps1"
    & "$env:SystemRoot\System32\WindowsPowerShell\v1.0\powershell.exe" -ExecutionPolicy Bypass -File "$work\install.ps1" | Out-Host
    & "$env:USERPROFILE\.local\bin\claude.exe" auth status | Out-Host
    Start-Kicad 'kicad.exe' $project
    Save-Picture '6-real-claude-code'
    Stop-Kicad
}

if( $failed ) { throw "Failed: $( $failed -join ', ' )" }
exit 0
