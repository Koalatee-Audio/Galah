# Regenerates BinChicken.audition.galahlab.json from the product lab graph:
# the pedal alone, then a clean NAM amp and a cab IR for listening in the lab.
# The product graph stays the pedal alone.
$ErrorActionPreference = 'Stop'
$folder = Split-Path -Parent $MyInvocation.MyCommand.Path
$pedalPath = Join-Path $folder 'BinChicken.galahlab.json'
$auditionPath = Join-Path $folder 'BinChicken.audition.galahlab.json'

$pedal = Get-Content $pedalPath -Raw | ConvertFrom-Json
$pedal.nextId = 32

$pedal.graph.nodes += [pscustomobject]@{
  id = 30; type = 'nam_model'; parameters = @{}
  state = @{ model = 'examples/assets/wavenet.nam' }
}
$pedal.graph.nodes += [pscustomobject]@{
  id = 31; type = 'ir'; parameters = @{}
  state = @{ ir = 'examples/assets/cab.wav' }
}
$pedal.graph.wires += [pscustomobject]@{ fromNode = 14; fromPort = 0; toNode = 27; toPort = 0 }
$pedal.graph.wires += [pscustomobject]@{ fromNode = 27; fromPort = 0; toNode = 28; toPort = 0 }
$pedal.graph.outputs = @([pscustomobject]@{ node = 28; port = 0 })

$positions = @{}
$pedal.positions.PSObject.Properties | ForEach-Object { $positions[$_.Name] = $_.Value }
$positions['2'] = @{ x = 1144; y = 1180 }
$positions['30'] = @{ x = 584; y = 1180 }
$positions['31'] = @{ x = 864; y = 1180 }
$pedal.positions = $positions

$pedal | ConvertTo-Json -Depth 100 | Set-Content $auditionPath
Write-Output "wrote $auditionPath"
