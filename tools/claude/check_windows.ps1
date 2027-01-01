# Starts the packaged program without MSYS2 on the PATH and takes pictures of the screen.
param( [string] $Folder, [string] $Demo, [string] $Pictures )

$ErrorActionPreference = 'Stop'
$env:PATH = "$env:SystemRoot\System32;$env:SystemRoot"
New-Item -ItemType Directory -Force $Pictures | Out-Null

# The programs are window programs, so PowerShell does not wait for them by itself.
function Invoke-Cli( [string[]] $Arguments )
{
    $process = Start-Process "$Folder\bin\kicad-cli.exe" -ArgumentList $Arguments -NoNewWindow -PassThru
    $null = $process.Handle # Without this, the exit code is lost

    if( -not $process.WaitForExit( 180000 ) )
    {
        $process.Kill()
        throw "kicad-cli $Arguments does not end"
    }

    if( $process.ExitCode -ne 0 ) { throw "kicad-cli $Arguments ended with code $( $process.ExitCode )" }
}

function Save-Window( [string] $Program, [string] $File, [string] $Picture )
{
    $process = Start-Process "$Folder\bin\$Program" -ArgumentList "`"$File`"" -PassThru
    $null = $process.Handle
    Start-Sleep -Seconds 45

    $area = [System.Windows.Forms.Screen]::PrimaryScreen.Bounds
    $image = New-Object System.Drawing.Bitmap $area.Width, $area.Height
    [System.Drawing.Graphics]::FromImage( $image ).CopyFromScreen( 0, 0, 0, 0, $image.Size )
    $image.Save( "$Pictures\$Picture" )

    if( $process.HasExited ) { throw "$Program closed by itself with code $( $process.ExitCode )" }
    Stop-Process -Id $process.Id -Force
}

Add-Type -AssemblyName System.Windows.Forms, System.Drawing

Invoke-Cli 'version'

# These load the Schematic Editor and the PCB Editor.
Invoke-Cli 'sch', 'export', 'netlist', '-o', "`"$Pictures\test.net`"", "`"$Demo.kicad_sch`""
Invoke-Cli 'pcb', 'export', 'svg', '--layers', 'F.Cu', '--mode-single', '-o', "`"$Pictures\test.svg`"", "`"$Demo.kicad_pcb`""

foreach( $name in 'test.net', 'test.svg' )
{
    if( -not ( Test-Path "$Pictures\$name" ) ) { throw "$name was not written" }
}

Save-Window 'kicad.exe' "$Demo.kicad_pro" 'project-window.png'
Save-Window 'eeschema.exe' "$Demo.kicad_sch" 'schematic-editor.png'
