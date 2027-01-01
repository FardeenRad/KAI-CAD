# Starts the packaged program without MSYS2 on the PATH and takes a picture of the screen.
param( [string] $Folder, [string] $Picture )

$ErrorActionPreference = 'Stop'
$env:PATH = "$env:SystemRoot\System32;$env:SystemRoot"

& "$Folder\bin\kicad-cli.exe" version
if( $LASTEXITCODE -ne 0 ) { throw "kicad-cli does not start: $LASTEXITCODE" }

$kicad = Start-Process "$Folder\bin\kicad.exe" -PassThru
Start-Sleep -Seconds 40

Add-Type -AssemblyName System.Windows.Forms, System.Drawing
$area = [System.Windows.Forms.Screen]::PrimaryScreen.Bounds
$image = New-Object System.Drawing.Bitmap $area.Width, $area.Height
[System.Drawing.Graphics]::FromImage( $image ).CopyFromScreen( 0, 0, 0, 0, $image.Size )
$image.Save( $Picture )

if( $kicad.HasExited ) { throw "KiCad closed by itself with code $( $kicad.ExitCode )" }
Stop-Process -Id $kicad.Id -Force
