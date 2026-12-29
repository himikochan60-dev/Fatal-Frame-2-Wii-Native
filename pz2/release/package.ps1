# Project Zero 2: PC Edition. The build as a folder a player can start, and its zip. Never in it: game files, saves, settings, sign-in, logs, shader caches.
#   powershell -ExecutionPolicy Bypass -File src\pz2\release\package.ps1        (from the project folder; build first)
param([switch]$NoZip)
$ErrorActionPreference = "Stop"
$src = (Resolve-Path "$PSScriptRoot\..\..").Path; $root = (Resolve-Path "$src\..").Path; $build = "$root\build\pz2"; $name = "Project-Zero-2-NOBK-Online"; $dist = "$root\release\$name"
if ((Select-String -Path "$root\build\CMakeCache.txt" -Pattern '^CMAKE_BUILD_TYPE:.*=Release$' -Quiet) -ne $true) { throw "the build is not a Release build" }
if (Test-Path $dist) { Remove-Item $dist -Recurse -Force }
New-Item -ItemType Directory -Force "$dist\resources\licenses", "$dist\data", "$dist\tools" | Out-Null
Copy-Item "$build\pz2.exe" "$dist\Project Zero 2.exe"
Copy-Item "$build\SDL3.dll" "$dist\"
# DLSS, Reflex and FSR: the signed files of the public SDKs. nvngx_dlssnr.dll (DLSS 5) is not among them: the player puts his own beside the exe
foreach ($f in "sl.interposer.dll", "sl.common.dll", "sl.dlss.dll", "sl.dlss_d.dll", "sl.dlss_g.dll", "sl.reflex.dll", "sl.pcl.dll", "nvngx_dlss.dll", "nvngx_dlssd.dll", "nvngx_dlssg.dll", "NvLowLatencyVk.dll", "amd_fidelityfx_dx12.dll") { Copy-Item "$build\$f" "$dist\" }
# the Visual C++ runtime beside the exe: a PC without it would only show a missing-DLL message
$crt = Get-ChildItem "$env:ProgramFiles\Microsoft Visual Studio\*\*\VC\Redist\MSVC\*\x64\Microsoft.VC*.CRT" -Directory | Sort-Object FullName -Descending | Select-Object -First 1
if (-not $crt) { throw "the Visual C++ redistributable folder was not found" }
foreach ($f in "msvcp140.dll", "msvcp140_1.dll", "msvcp140_2.dll", "msvcp140_atomic_wait.dll", "vcruntime140.dll", "vcruntime140_1.dll") { Copy-Item "$($crt.FullName)\$f" "$dist\" }
foreach ($d in "shaders", "menu", "achievements", "first") { if (-not (Test-Path "$build\data\$d")) { throw "data\$d is missing" }; Copy-Item "$build\data\$d" "$dist\data\" -Recurse }
Get-ChildItem "$dist\data" -Recurse -Include *.py, *.bin | Where-Object { $_.Name -notlike "*.spv" -and $_.DirectoryName -notlike "*shaders*" } | Remove-Item -Force
# the shaders the game has asked for so far (our own shader source with the state numbers of a draw): without them a new PC compiles them during the title screen
Copy-Item "$build\data\dx_tev_cache.bin" "$dist\data\shaders\tev_seed.bin"
foreach ($d in "previews", "steam") { Copy-Item "$build\$d" "$dist\" -Recurse }
Copy-Item "$build\tools\nodtool.exe" "$dist\tools\"
$l = "$dist\resources\licenses"
Copy-Item "$src\LICENSE" "$l\LICENSE-GPL-3.0.txt"; Copy-Item "$PSScriptRoot\THIRD_PARTY_NOTICES.md" "$l\"
Copy-Item "$root\build\_deps\sdl3-src\LICENSE.txt" "$l\SDL3.txt"; Copy-Item "$root\build\_deps\imgui-src\LICENSE.txt" "$l\imgui.txt"; Copy-Item "$src\third_party\smaa\LICENSE.txt" "$l\SMAA.txt"
Copy-Item "$root\build\_deps\miniz-src\LICENSE" "$l\miniz.txt"; Copy-Item "$root\build\_deps\nlohmann_json-src\LICENSE.MIT" "$l\nlohmann-json.txt"
Copy-Item "$src\pz2\data\tools\nodtool-license.txt" "$l\nodtool.txt"; Copy-Item "$src\pz2\data\menu\Fondamento-OFL.txt" "$l\"; Copy-Item "$src\pz2\release\stb.txt" "$l\stb.txt"
$sl = "$root\build\_deps\streamline-src"
Copy-Item "$sl\license.txt" "$l\NVIDIA-Streamline.txt"; Copy-Item "$sl\3rd-party-licenses.md" "$l\NVIDIA-Streamline-3rd-party.md"; Copy-Item "$sl\bin\x64\nvngx_dlss.license.txt" "$l\NVIDIA-DLSS.txt"; Copy-Item "$sl\bin\x64\reflex.license.txt" "$l\NVIDIA-Reflex.txt"
Copy-Item "$root\build\_deps\fidelityfx-src\sdk\LICENSE.txt" "$l\AMD-FidelityFX.txt"
# nothing personal and nothing of the disc
foreach ($bad in "userdata", "saves", "game", "disc", "nvngx_dlssnr.dll", "textures_hd") { if (Test-Path "$dist\$bad") { throw "$bad is in the package: stop" } }
$stray = Get-ChildItem $dist -Recurse -File | Where-Object { $_.Extension -in ".dol", ".rvz", ".iso", ".wbfs", ".brstm", ".brsar", ".thp", ".tpl", ".log", ".map", ".pdb", ".ini" }
if ($stray) { throw "not for a package: $($stray.Name -join ', ')" }
# resources\nobk_version.txt: what F1 > SETTINGS > Update compares with nobkonline.com/zero2/update/ (signed by make_update.ps1, on the owner's word)
$version = Get-Date -Format "yyyy.MM.dd.HHmm"
$lines = @("NOBK-UPDATE 1", "game zero2", "version $version", "base https://nobkonline.com/zero2/update/$version/files/")
foreach ($f in (Get-ChildItem $dist -Recurse -File | Sort-Object FullName)) { $lines += "file " + (Get-FileHash $f.FullName -Algorithm SHA256).Hash.ToLower() + " " + $f.Length + " " + $f.FullName.Substring($dist.Length + 1).Replace('\', '/') }
[IO.File]::WriteAllText("$dist\resources\nobk_version.txt", ($lines -join "`n") + "`n", (New-Object Text.UTF8Encoding($false)))
$mb = [math]::Round((Get-ChildItem $dist -Recurse -File | Measure-Object Length -Sum).Sum / 1MB); Write-Host "Package $version ($mb MB): $dist"
if (-not $NoZip) {   # names with "/" ([deck]: Compress-Archive writes "\")
  Add-Type -AssemblyName System.IO.Compression, System.IO.Compression.FileSystem
  $zip = "$root\release\$name-$version.zip"; $fs = [IO.File]::Open($zip, [IO.FileMode]::CreateNew); $za = New-Object IO.Compression.ZipArchive($fs, [IO.Compression.ZipArchiveMode]::Create)
  try { Get-ChildItem $dist -Recurse -File | ForEach-Object { [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile($za, $_.FullName, $name + "/" + $_.FullName.Substring($dist.Length + 1).Replace('\', '/'), [IO.Compression.CompressionLevel]::Optimal) } } finally { $za.Dispose(); $fs.Dispose() }
  $c = [IO.Compression.ZipFile]::OpenRead($zip); try { $bad = @($c.Entries | Where-Object { $_.FullName -like '*\*' }).Count; $n = $c.Entries.Count } finally { $c.Dispose() }; if ($bad) { throw "zip names with a backslash: $bad" }
  Write-Host "Zip: $zip ($n files, $([math]::Round((Get-Item $zip).Length / 1MB)) MB, SHA-256 $((Get-FileHash $zip -Algorithm SHA256).Hash.ToLower()))"
}
