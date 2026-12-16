param(
	[string[]]$Extrafiles,
	# [Parameter(Mandatory=$false)]
	[switch]$runbochs, [switch]$run,
	# [Parameter(Mandatory=$false)]
	[switch]$clear, [switch]$broadimage,
	[Parameter(Mandatory=$false)][int]$SectorNum,
	[Parameter(Mandatory=$false)][int]$Reserved,
	[Parameter(Mandatory=$false)][int]$Hidden,
	[switch]$emudebug,
	[switch]$InstallOS,
	[Parameter(Mandatory=$true)][string]$PREFIX = (Get-Date -Format "yyyy-MM-dd-ss").ToString(),
	[Parameter(Mandatory=$false)][int]$SectorSize = 512,
	[string]$imagetype = 'default',
	[switch]$enablevars, [switch]$nocompile
)
$GCC = 'gcc'
# $NASM = ${env:NASM}
$NASM = 'nasm'
$QEMU = if(${env:qemu-x86_64}){${env:qemu-x86_64}}else{'qemu-system-x86_64'}
# $BOCHS = if(${env:bochs}){${env:bochs}}else{'bochs'}
$BOCHS = "compile/toolchain/bochs/bin/bochs.exe"
# $STDLIB = Join-Path (Get-Location) "\src\kernel\lib32\stdkernel\stdkernel.ps1"
$Build = Join-Path (Get-Location) ('Build\Build-' + $PREFIX)
$Image = Join-Path $Build 'disk.img'
$BootPartitionDir = Join-Path $Build 'boot-part/'
$RootPartitionDir = Join-Path $Build 'root-part/'
$RootPartitionServicesDir = Join-Path $RootPartitionDir "services/"
# $BootPartitionBlob = Join-Path $BootPartitionDir 'legacyblob.bin'
$UEFIBootBlob = Join-Path $BootPartitionDir 'efi/boot/bootx64.efi'
$BroadImageFile = Join-Path (Get-Location) 'Build\temp\image.img'
$Objdir = Join-Path $Build 'objs'
$DiskConfigJson = Join-Path (Get-Location) 'compile\disk-config.json'
$GPTScript = Join-Path (Get-Location) 'compile\emu\GPT.ps1'
$FSScript = Join-Path (Get-Location) 'compile\emu\FS.ps1'
$InstallFile = Join-Path (Get-Location) 'compile\install.bos'

$SHELLDRIVER = Join-Path (Get-Location) 'tools/build-suite/build.ps1'

$BOCHSRC = Join-Path $Build '.bochsrc'
$BOCHSLOG = Join-Path $Build 'bochs.log'
$debuglog = Join-Path $Build 'emudebug.log'
$debuggerlog = Join-Path $Build 'debugger.log'
# $EFIDebugFile = Join-Path $Objdir 'debug.efi'
if(-not (Test-Path $debuggerlog)){New-Item $debuggerlog -ItemType File -Force}


$bochsbinariesfolder = 'C:/GitHub/BlockyOS/compile/toolchain/bochs/share/bochs'
$firmwarefolder = $firmwarefolder = Join-Path (Get-Location) "compile/toolchain/uefi/$($imagetype)"
if(-not (Test-Path $firmwarefolder)){
	Log-Write "Invalid Image Type: [$($imagetype)`t$($firmwarefolder)]"
	return 1
}

$ovmfcode = Join-Path $firmwarefolder "OVMF$(if($imagetype -notmatch "default"){'_CODE'}).fd"
$ovmfvars = Join-Path $firmwarefolder 'OVMF_VARS.fd'
# if($enablevarsbackup){
#     Copy-Item -Path (Join-Path (Get-Location) "compile/toolchain/uefi/vars-backup/$(if($imagetype -eq 'debug'){'DEBUG'}else{'RELEASE'})x64_OVMF_VARS.fd") -Destination $ovmfvars}
# $ovmfshell = Join-Path $firmwarefolder 'SHELL.efi'
# $gdbRemote = '1234'

# -device ahci,id=ahci \
#   -device ide-hd,drive=disk,bus=ahci.0
$args_qemu = @(
	'-vga', 'std', 
	'-cpu', 'Skylake-Client-v4,+pdpe1gb,pmu=off', 
	'-m', '4G', '-no-reboot', '-no-shutdown', 
	'-accel', "$(if($IsLinux){'kvm'}elseif($IsMacOS){'hvf'}elseif($IsWindows){'whpx'}else{'tcg'})",
	'-machine', 'q35', '-smp', '2', 
	'-net', 'none', 
	'-L', $firmwarefolder,
	'-drive', "if=pflash,format=raw,readonly=on,file=$($ovmfcode)",
	'-drive', "file=$($Image),format=raw,if=none,id=maindrive", 
	'-debugcon', "file:$($debuggerlog)", '-global', 'isa-debugcon.iobase=0xe9', 

	'-device', 'ahci,id=ahci_', '-device', 'ide-hd,drive=maindrive,bus=ahci_.0', 
	'-device', $(if($IsLinux){'virtio-gpu-pci,hostmem=256M,blob=true'}else{'virtio-gpu-pci'}), 
	'-device', 'pcie-root-port,id=rp1,slot=1,chassis=1', 

	'-device', 'qemu-xhci,id=xhci', '-device', 'usb-kbd,bus=xhci.0', 
	'-display', 'sdl,gl=on', '-serial', 'none', '-monitor', 'tcp:127.0.0.1:5555,server,nowait'
)
if($enablevars){$args_qemu += '-drive', "if=pflash,format=raw,file=$($ovmfvars)"}
# if($imagetype -eq 'debug'){$args_qemu += '-s', '-S'}
$BOCHSFILE = "
cpu: model=corei7_skylake_x, ips=50000000, count=2, reset_on_triple_fault=1, ignore_bad_msrs=1, quantum=1
boot: disk
memory: guest=4096, host=1024
config_interface: win32config
display_library: sdl2

magic_break: enabled=1
fw_cfg: enabled=1
usb_xhci: enabled=1, n_ports=8, port5=keyboard, options5=`"speed:full, debug`", port6=mouse, options6=`"speed:full, debug`"
keyboard: type=mf, serial_delay=150, paste_delay=100000

sound: driver=default
speaker: enabled=1, mode=sound
pci: enabled=1, chipset=i440fx, slot1=pcivga, slot2=
vga: extension=vbe, update_freq=10, realtime=1, vbe_memsize=32, ddc=builtin
clock: sync=slowdown, time0=local

magic_break: enabled=1
port_e9_hack: enabled=1, all_rings=1

debugger: $($debuggerlog)
log: $($BOCHSLOG)
panic: action=ask
error: action=report
warn: action=report
info: action=report
debug: action=ignore, hdimage=report, harddrv=report, usb_xhci=report

romimage: file=$($ovmfcode), address=0x00000000
vgaromimage: file=$(Join-Path $bochsbinariesfolder 'VGABIOS-lgpl-latest.bin')
ahci: enabled=1, port=0, type=disk, path=`"$($Image)`", mode=flat
"

# $gdbCommandFile = Join-Path $Build 'gdb-command.log'
# $gdbCommandContent = "
# target remote localhost:1234

# #	Set the watchpoint on the 64-bit memory location
# watch *(unsigned long long*)0x10000

# #	Apply the condition to the watchpoint (`$bpnum targets the watchpoint just created)
# condition `$bpnum *(unsigned long long*)0x10000 == 0xDEADBEEF

# continue

# # Execution breaks when 0x10000 is updated with 0xDEADBEEF
# set `$base = *(unsigned long long*)0x10008

# # Note: Use forward slashes in GDB paths to prevent backslash escaping issues
# add-symbol-file $EFIDebugFile -o `$base

# si
# "

function UEFI-Populate{
	param(
		[string]$PartitionBlob,
		[string[]]$Partitions,
		[string]$DiskBytes
	)
	Img-Push -data (Get-Content $PartitonBlob)
	foreach($blob in $Partitions){Img-Push -data (Get-Content $blob)}
	Img-Push -data (Get-Content $DiskBytes)
}

function Log-Write{
	param(
		[string]$Msg,
		[System.ConsoleColor]$color
	)
	$clean = ""
	$esc=[char]27
	if($color){
		Write-Host $Msg -ForegroundColor $color
		$clean = $Msg -replace "$esc(?:\[[0-9;?]*[ -/]*[@-~]|][^\a]*\a|P.*?$esc\\|X.*?$esc\\|\^.*?$esc\\|_.*?$esc\\|[@-Z\\-_])",""
	}else{
		Write-Host $Msg
		$clean = $Msg
	}
	$success = $false
	do{
		$success = $true
		try{
			if(-not (Test-Path $debuglog)){New-Item $Log -ItemType File}
			Add-Content -Path $debuglog -Value $clean
		}catch{$success = $true}
	}while($success -eq $false)
}


function Img-Push{
	param([byte[]]$data)
	$file = [System.IO.File]::Open($Image, [System.IO.FileMode]::Append, [System.IO.FileAccess]::Write)
	try{
		# Write the data first
		$file.Write($data, 0, $data.Length)
		(Img-Pad)
	}finally{
		if($file){
			try{$file.Close()}catch{}
			try{$file.Dispose()}catch{}
		}
	}
}

function Img-Pad{
	# Ensure no processes are holding the file
	Start-Sleep -Milliseconds 500
	$attemptCount = 0
	while($attemptCount -lt 5){
		try{
			$file = [System.IO.File]::Open($Image, [System.IO.FileMode]::Append, [System.IO.FileAccess]::Write)
			break
		}catch{
			$attemptCount++
			if($attemptCount -ge 5){throw}
			Start-Sleep -Milliseconds 1000
		}
	}
	$currentSize = (Get-Item $Image).Length
	$padding = ($SectorSize - ($currentSize % $SectorSize)) % $SectorSize
	try{
		if($padding -gt 0){
			$padBytes = New-Object byte[] $padding
			$file.Write($padBytes, 0, $padding)
			Log-Write -color Yellow "Padded $($Image) with $($padding) bytes."
		}
	}finally{$file.Close()}
}

function Prepare{
	if($clear -eq $true){
		(Get-ChildItem -Path (Join-Path (Get-Location) "/Build/") -File -Recurse) | ForEach-Object{
			if(($_.BaseName -inotmatch "disk**") -and ($_.FullName -inotmatch "**.dmp.log")){Remove-Item $_.FullName -Force -Recurse}
		}
		New-Item -Path $Build -ItemType Directory -Force
	}else{
        (Get-ChildItem -Path (Join-Path (Get-Location) "/Build/") -File -Recurse) | ForEach-Object{
            if($_.Extension -imatch "o"){Remove-Item $_.FullName -Force -Recurse}
        }
    }
	if($broadimage){
		if(-not (Test-Path $BroadImageFile)){
			New-Item -Path (Split-Path $BroadImageFile -Parent) -ItemType Directory -Force | Out-Null
			New-Item -Path $BroadImageFile -ItemType File -Force
		}elseif(-not $InstallOS){Remove-Item -Path $BroadImageFile -Force}
	}
	if(-not(Test-Path $Objdir)){New-Item -Path $Objdir -ItemType Directory -Force}
	if(-not(Test-Path $RootPartitionDir)){New-Item -Path $RootPartitionDir -ItemType Directory -Force}
	if(-not(Test-Path $RootPartitionServicesDir)){New-Item -Path $RootPartitionServicesDir -ItemType Directory -Force}
	if(-not(Test-Path $BootPartitionDir)){New-Item -Path $BootPartitionDir -ItemType Directory -Force}
	if(-not(Test-Path $debuglog)){New-Item -Path $debuglog -ItemType File -Force}
	if(-not(Test-Path $Image)){New-Item -Path $Image -ItemType File -Force}
	$LOSE = Out-Null ((& $NASM -v) 2>&1)
	if($LASTEXITCODE -ne 0){
		Log-Write -color Red -Msg "NASM not found at $($NASM). Please install NASM."
		return 1
	}
	$LOSE = ((& 'gcc' -v) 2>&1)
	if($LASTEXITCODE -ne 0){
		Log-Write -color Red -Msg "GCC not found at $(GCC). Please install GCC."
		return 1
	}
	if(-not(Test-Path $BOCHSRC)){
		New-Item -Path $BOCHSRC -ItemType File -Force
		Add-Content -Path $BOCHSRC -Value $BOCHSFILE
	}
}

function Parse-Number{
	param([string]$s)
	$s = $s.Trim()
	if ($s -match '^0x([0-9A-Fa-f]+)$'){ return [int64]::Parse($matches[1], [System.Globalization.NumberStyles]::HexNumber) }
	if ($s -match '^[0-9]+$'){ return [int64]$s }
	if ($s -match '0x([0-9A-Fa-f]+)'){ return [int64]::Parse($matches[1], [System.Globalization.NumberStyles]::HexNumber) }
	if ($s -match '([0-9]+)'){ return [int64]$matches[1] }
	throw "Unable to parse number from '$s'"
}

function Handle-PadToken{
	param(
		[string]$token
		# [string]$filePath  # required for \a
	)
	try{
		if($null -eq $token){throw "Token is null"}
		if($token.StartsWith('\x')){
			$num = Parse-Number $token.Substring(2)
			if($num -lt 0){throw "Negative size not allowed"}
			$data = New-Object byte[] $num
			Img-Push -data $data
			return
		}

		if($token.StartsWith('\a')){
			# if (-not $filePath){ Log-Write -color Red -Msg "Missing file path for `\a token"; return }
			# if (-not (Test-Path $filePath)){ Log-Write -color Red -Msg "File not found: $filePath"; return }

			$num = Parse-Number $token.Substring(2)
			if($num -lt 0){throw "Negative address not allowed"}

			$fileLen = (Get-Item $file).Length
			if($fileLen -gt $num){
				Log-Write -color Red -Msg "Error: file length ($($fileLen)) exceeds target ($($num))."
				return
			}

			$pad = $num - $fileLen
			if($pad -gt 0){
				$data = New-Object byte[] $pad
				Img-Push -data $data
			}else{Log-Write -color Yellow -Msg "No padding needed; file length equals target."}
			return
		}
		Log-Write -color Red -Msg "Token not recognized: $($token)"
	}catch{Log-Write -color Red -Msg "Handle-PadToken error: $($_.Exception.Message)"}
}

(Prepare)

if(-not $nocompile){
	# Log-Write -color Cyan "===== Step 1: Compile Bootloaders ====="
	# Log-Write -color Cyan "===== Step 1.1: Compile Legacy BootLoader Blob ====="
	# if(-not (Test-Path $BootPartitionDir)){New-Item -Path $BootPartitionDir -ItemType Directory -Force | Out-Null}
	# (& "$(Join-Path (Get-Location) 'src/Boot/Legacy/legacy.ps1')" -prefix $PREFIX -NASM $NASM -GCC $GCC -EMUOUT $BootPartitionDir)
	# if(-not (Test-Path $BootPartitionBlob)){
	# 	Log-Write -color Red -Msg "Legacy Bootloader blob not created: $BootPartitionBlob"
	# 	return 1
	# }
	# Log-Write -color Green "Legacy bootloader compiled: $BootPartitionBlob"

	Log-Write -color Cyan "===== Step 1.2: Compile UEFI BootLoader Blob ====="
	(& "$(Join-Path (Get-Location) 'src/Boot/UEFI/UEFI.ps1')" -prefix $PREFIX -NASM $NASM -GCC $GCC -EMUOUT $BootPartitionDir -ENABLEDEBUGGABLE ($imagetype -eq 'debug') -layoutjson $DiskConfigJson)
	if(-not (Test-Path $UEFIBootBlob)){
		Log-Write -color Red -Msg "UEFI Bootloader blob not created: $UEFIBootBlob"
		return 1
	}
	Log-Write -color Green "UEFI bootloader compiled: $UEFIBootBlob"
}

Log-Write -color Cyan "===== Step 2: Validate or Create Disk Layout (GPT) ====="
$GPTScriptErr = 0
do{
    if(Test-Path $Image){
        Log-Write -color Yellow "Validating existing disk image: $($Image)"
        try{$GPTScriptErr = (& $GPTScript -OutputImage $Image -Validate -Verbose)}catch{$GPTScriptErr = 1}
        if($GPTScriptErr -eq 0){
            Log-Write -color Green "GPT is healthy. Skipping GPT rebuild."
            if(-not (Test-Path $DiskConfigJson)){
                Log-Write -color Red -Msg "Disk config not found: $DiskConfigJson"
                return 1
            }
            break
        }else{Log-Write -color Red "GPT incorrect or invalid. Rebuilding GPT..."}
    }else{Log-Write -color Yellow "Disk image not found. Creating a new GPT disk..."}
    Log-Write -color Yellow "Creating GPT disk: $($Image)"
    (& $GPTScript -LayoutJson $DiskConfigJson -OutputImage $Image -LogFile (Join-Path $Build "gpt.log") -Verbose)
}while($GPTScriptErr -ne 0)

if($InstallOS){
	if(-not (Test-Path $FSScript)){
		Log-Write -color Red "FS script not found: $FSScript"
		return 1
	}
	Log-Write -color Yellow "InstallOS requested: formatting disk with FS.ps1."
	$FSErr = (& $FSScript -PartitionName 'Boot' -FileSystemType 'FAT32' -PartitionFlag 'efi-boot' -DiskImage $Image -SourceDirectory $BootPartitionDir -LogFile (Join-Path $Build "fs-install.log") -Verbose)
	if($FSErr -ne 0){
		Log-Write -color Red "FS formatting failed during InstallOS. Aborting."
		return 1
	}
	if(-not (Test-Path $InstallFile)){
		Log-Write -color Red "Install file not found: $InstallFile"
		return 1
	}
	Log-Write -color Yellow "Running install.bos in current directory."
	(& $SHELLDRIVER -SHELLSCRIPT $InstallFile)
}

# Optimise by Using ShortCut
if($broadimage){New-Item -Path (Join-Path (Get-Location) '/Build/temp/image.img') -ItemType SymbolicLink -Value $Image -Force}

if($run){
	Log-Write -color Yellow -Msg "Command:  $($QEMU) $($args_qemu -join ' ') "
	$QEMUOUT = ""
	$env:OVMF_DEBUG = 'all'
	# if($imagetype -eq 'debug'){
	# 	$qemuProcess = Start-Process -FilePath $QEMU -ArgumentList $args_qemu -PassThru
	# 	New-Item $gdbCommandFile -ItemType File -Force -Value $gdbCommandContent
	# 	# Add-Content $gdbCommandFile 
	# 	Log-Write "gdb -x $($gdbCommandFile)"
	# 	$gdbProcess = Start-Process -FilePath gdb -ArgumentList @('-x', $gdbCommandFile.Replace('\\','/')) -PassThru
	# }else{$QEMUOUT = & $QEMU @args_qemu 2>&1}
	$QEMUOUT = & $QEMU @args_qemu 2>&1
	Log-Write "$($QEMUOUT -join "`n")"
}elseif($runbochs){
	$env:Path += $Build
	Copy-Item -Path (Get-ChildItem -Path (Get-Location) -Name -Filter "bx_enh_dbg.ini") -Destination (Join-Path $Build "\bx_enh_dbg.ini")
	Log-Write -Msg "$($BOCHS) -f $($BOCHSRC) -q -dbg_gui -dbglog $($debuggerlog)`n`n `"$((Get-Content $BOCHSRC) -join "`n")`"" -color Blue
	& $BOCHS '-f' $BOCHSRC '-q' '-dbg_gui' '-dbglog' $($debuggerlog)
	# Copy-Item -Path (Join-Path $Build "\bx_enh_dbg.ini") -Destination (Get-ChildItem -Path (Get-Location) -Name -Filter "bx_enh_dbg.ini")
}