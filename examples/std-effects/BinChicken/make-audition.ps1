# Regenerates BinChicken.audition.galahlab.json from the product document:
# the pedal alone, then a clean NAM amp and a cab IR for listening in the lab.
# The product graph stays the pedal alone.
$ErrorActionPreference = 'Stop'
$folder = Split-Path -Parent $MyInvocation.MyCommand.Path
$pedalPath = Join-Path $folder 'BinChicken.galahlab.json'
$auditionPath = Join-Path $folder 'BinChicken.audition.galahlab.json'

$pedal = Get-Content $pedalPath -Raw | ConvertFrom-Json
$pedal.nextId = 18

$pedal.graph.nodes += [pscustomobject]@{
  id = 16; type = 'nam_model'; parameters = @{}
  state = @{ model = 'examples/SimpleAmp/resources/wavenet.nam' }
}
$pedal.graph.nodes += [pscustomobject]@{
  id = 17; type = 'ir'; parameters = @{}
  state = @{ ir = 'examples/SimpleAmp/resources/cab.wav' }
}
$pedal.graph.wires += [pscustomobject]@{ fromNode = 12; fromPort = 0; toNode = 13; toPort = 0 }
$pedal.graph.wires += [pscustomobject]@{ fromNode = 13; fromPort = 0; toNode = 14; toPort = 0 }
$pedal.graph.outputs = @([pscustomobject]@{ node = 14; port = 0 })

$positions = @{}
$pedal.positions.PSObject.Properties | ForEach-Object { $positions[$_.Name] = $_.Value }
$positions['2'] = @{ x = 1144; y = 780 }
$positions['16'] = @{ x = 584; y = 780 }
$positions['17'] = @{ x = 864; y = 780 }
$pedal.positions = $positions

$pedal | ConvertTo-Json -Depth 100 | Set-Content $auditionPath
Write-Output "wrote $auditionPath"
