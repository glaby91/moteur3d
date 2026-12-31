# Windows PowerShell can inherit PowerShell 7 module paths from its parent.
if ($PSVersionTable.PSEdition -eq 'Desktop') {
    $desktopModules = [IO.Path]::Combine($PSHOME, 'Modules')
    $env:PSModulePath = $desktopModules + [IO.Path]::PathSeparator + $env:PSModulePath
}
# Permit Cloud Files placeholders while rejecting junctions and symbolic links.
function Get-WarpSha256([string]$Path) {
    $stream = [IO.File]::OpenRead($Path)
    $sha = [Security.Cryptography.SHA256]::Create()
    try { return [BitConverter]::ToString($sha.ComputeHash($stream)).Replace('-','').ToLowerInvariant() }
    finally { $sha.Dispose(); $stream.Dispose() }
}

function Initialize-WarpPathSafety {
  if (-not ('WarpPathSafety' -as [type])) {
    Add-Type -TypeDefinition @'
using System;
using System.ComponentModel;
using System.Runtime.InteropServices;
using System.Runtime.InteropServices.ComTypes;

public static class WarpPathSafety {
    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
    private struct FindData {
        public uint attributes;
        public System.Runtime.InteropServices.ComTypes.FILETIME creation, access, write;
        public uint sizeHigh, sizeLow, tag, reserved;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 260)] public string name;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 14)] public string alternate;
    }
    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true, ExactSpelling = true)]
    private static extern IntPtr FindFirstFileW(string path, out FindData data);
    [DllImport("kernel32.dll", SetLastError = true)]
    private static extern bool FindClose(IntPtr handle);

    public static uint ReparseTag(string path) {
        FindData data;
        IntPtr handle = FindFirstFileW(path, out data);
        if (handle == new IntPtr(-1)) throw new Win32Exception(Marshal.GetLastWin32Error());
        try { return data.tag; } finally { FindClose(handle); }
    }
    public static bool IsCloudTag(uint tag) {
        return (tag & 0xFFFF0FFFu) == 0x9000001Au;
    }
}
'@
  }
}

function Assert-WarpSafePath([string]$Path, [switch]$RequireExisting) {
    $p = [IO.Path]::GetFullPath($Path)
    while ($p) {
        if (Test-Path -LiteralPath $p) {
            $item = Get-Item -LiteralPath $p -Force
            if ($item.Attributes -band [IO.FileAttributes]::ReparsePoint) {
                Initialize-WarpPathSafety
                $tag = [WarpPathSafety]::ReparseTag($p)
                if (![WarpPathSafety]::IsCloudTag($tag)) {
                    throw ('Lien ou point de montage interdit {0} (0x{1:X8})' -f $p,$tag)
                }
            }
        } elseif ($RequireExisting) { throw "Chemin absent $p" }
        $parent = [IO.Path]::GetDirectoryName($p)
        if ($parent -eq $p) { break }
        $p = $parent
    }
}
