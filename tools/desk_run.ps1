<#
.SYNOPSIS
Runs one command (ctest, a test program, run_tests.ps1 through powershell) on
a private desktop of its own, so that no window of the programs it starts, nor
of the programs they start, reaches the interactive desktop.

.DESCRIPTION
Windows PowerShell 5.1 or later only. Creates a desktop on this process's
window station, starts the command with CreateProcessW naming that desktop in
STARTUPINFOW.lpDesktop ("<station>\<desktop>"), waits for it, closes the
desktop and exits with the command's exit status.

Why the desktop is named at the start and not set on a thread: a process
started with lpDesktop null takes its parent's startup desktop (the desktop
named when the parent itself was started), never the desktop the creating
thread was moved to with SetThreadDesktop, and PowerShell's Start-Process,
System.Diagnostics.Process, ctest (libuv), Python's subprocess and the UCRT's
spawn all leave lpDesktop null. A runner that moves its own thread and then
starts ctest that way leaves ctest, and so every test and every program a
test starts (gui_forms_mcp_launch_probe from tools/mcp_launch_check.py and
tools/attach_socket_check.py, hosted programs, the shared runners), on the
interactive desktop: the windows Shadow saw on 2026-12-03. Named here, the
desktop is ctest's startup desktop, and each descendant inherits it through
those null lpDesktop starts.

The command keeps this console and its standard handles (they are made
inheritable for the start). Tests labelled foreground or input_desktop need
the input desktop and fail on a private one: leave them out (-LE).

.EXAMPLE
powershell -ExecutionPolicy Bypass -File tools/desk_run.ps1 ctest --test-dir build -j8 -LE 'foreground|input_desktop'
#>
# No param block: the command's own options (-j8, -LE, --test-dir) must reach
# it untouched, and PowerShell would bind them, or a prefix of them, to the
# script's parameters. $args[0] is the program (a path, or a name on PATH);
# the rest are its arguments, quoted for its command line as given.
if ($args.Count -lt 1) {
    [Console]::Error.WriteLine('usage: desk_run.ps1 <program> [arguments...]')
    exit 2
}
$Program = [string]$args[0]
$Arguments = @()
if ($args.Count -gt 1) {
    $Arguments = @($args[1..($args.Count - 1)] | ForEach-Object { [string]$_ })
}

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

Add-Type -TypeDefinition @'
using System;
using System.ComponentModel;
using System.Runtime.InteropServices;
using System.Text;

public static class GuiFormsDeskRun {
    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
    private struct StartupInfo {
        public int cb;
        public string lpReserved;
        public string lpDesktop;
        public string lpTitle;
        public int dwX;
        public int dwY;
        public int dwXSize;
        public int dwYSize;
        public int dwXCountChars;
        public int dwYCountChars;
        public int dwFillAttribute;
        public int dwFlags;
        public short wShowWindow;
        public short cbReserved2;
        public IntPtr lpReserved2;
        public IntPtr hStdInput;
        public IntPtr hStdOutput;
        public IntPtr hStdError;
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct ProcessInformation {
        public IntPtr hProcess;
        public IntPtr hThread;
        public int dwProcessId;
        public int dwThreadId;
    }

    private const int StartfUseStdHandles = 0x100;
    private const uint GenericAll = 0x10000000;
    private const int UoiName = 2;
    private const uint HandleFlagInherit = 1;
    private const uint Infinite = 0xFFFFFFFF;
    private const uint WaitObject0 = 0;

    [DllImport("user32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    private static extern IntPtr CreateDesktopW(string name, IntPtr device, IntPtr mode, uint flags, uint access,
                                                IntPtr attributes);
    [DllImport("user32.dll", SetLastError = true)]
    private static extern bool CloseDesktop(IntPtr desktop);
    [DllImport("user32.dll", SetLastError = true)]
    private static extern IntPtr GetProcessWindowStation();
    [DllImport("user32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    private static extern bool GetUserObjectInformationW(IntPtr handle, int index, StringBuilder info, int length,
                                                         out int needed);
    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    private static extern bool CreateProcessW(string application, StringBuilder commandLine, IntPtr processAttributes,
                                              IntPtr threadAttributes, bool inheritHandles, uint flags,
                                              IntPtr environment, string directory, ref StartupInfo startup,
                                              out ProcessInformation information);
    [DllImport("kernel32.dll", SetLastError = true)]
    private static extern uint WaitForSingleObject(IntPtr handle, uint milliseconds);
    [DllImport("kernel32.dll", SetLastError = true)]
    private static extern bool GetExitCodeProcess(IntPtr process, out uint code);
    [DllImport("kernel32.dll", SetLastError = true)]
    private static extern bool CloseHandle(IntPtr handle);
    [DllImport("kernel32.dll", SetLastError = true)]
    private static extern IntPtr GetStdHandle(int which);
    [DllImport("kernel32.dll", SetLastError = true)]
    private static extern bool SetHandleInformation(IntPtr handle, uint mask, uint flags);

    private static Win32Exception Failure(string call) {
        return new Win32Exception(Marshal.GetLastWin32Error(), call + " failed");
    }

    // One argument as CommandLineToArgvW and the UCRT read it back: quoted
    // when empty or holding a space, tab or quote; backslashes doubled
    // before a quote and before the closing quote.
    public static string Quote(string argument) {
        if (argument.Length != 0 && argument.IndexOfAny(new char[] { ' ', '\t', '"' }) < 0) return argument;
        StringBuilder quoted = new StringBuilder("\"");
        int backslashes = 0;
        foreach (char c in argument) {
            if (c == '\\') {
                backslashes += 1;
                continue;
            }
            if (c == '"') {
                quoted.Append('\\', backslashes * 2 + 1);
            } else {
                quoted.Append('\\', backslashes);
            }
            backslashes = 0;
            quoted.Append(c);
        }
        quoted.Append('\\', backslashes * 2);
        quoted.Append('"');
        return quoted.ToString();
    }

    private static string StationName() {
        IntPtr station = GetProcessWindowStation();
        if (station == IntPtr.Zero) throw Failure("GetProcessWindowStation");
        StringBuilder name = new StringBuilder(256);
        int needed;
        if (!GetUserObjectInformationW(station, UoiName, name, name.Capacity * 2, out needed)) {
            throw Failure("GetUserObjectInformationW");
        }
        return name.ToString();
    }

    // Standard handles the child can inherit; a handle that is absent or
    // cannot be marked is passed as it is (the child then has none).
    private static IntPtr Inheritable(int which) {
        IntPtr handle = GetStdHandle(which);
        if (handle != IntPtr.Zero && handle != new IntPtr(-1)) {
            SetHandleInformation(handle, HandleFlagInherit, HandleFlagInherit);
        }
        return handle;
    }

    // Runs application with commandLine on a new desktop; the exit status.
    public static int Run(string application, string commandLine, string desktopName) {
        IntPtr desktop = CreateDesktopW(desktopName, IntPtr.Zero, IntPtr.Zero, 0, GenericAll, IntPtr.Zero);
        if (desktop == IntPtr.Zero) throw Failure("CreateDesktopW");
        try {
            StartupInfo startup = new StartupInfo();
            startup.cb = Marshal.SizeOf(typeof(StartupInfo));
            startup.lpDesktop = StationName() + "\\" + desktopName;
            startup.dwFlags = StartfUseStdHandles;
            startup.hStdInput = Inheritable(-10);
            startup.hStdOutput = Inheritable(-11);
            startup.hStdError = Inheritable(-12);
            ProcessInformation information;
            // CreateProcessW may write into the command line: a buffer.
            StringBuilder line = new StringBuilder(commandLine);
            if (!CreateProcessW(application, line, IntPtr.Zero, IntPtr.Zero, true, 0, IntPtr.Zero, null,
                                ref startup, out information)) {
                throw Failure("CreateProcessW");
            }
            CloseHandle(information.hThread);
            try {
                if (WaitForSingleObject(information.hProcess, Infinite) != WaitObject0) {
                    throw Failure("WaitForSingleObject");
                }
                uint code;
                if (!GetExitCodeProcess(information.hProcess, out code)) throw Failure("GetExitCodeProcess");
                return unchecked((int)code);
            } finally {
                CloseHandle(information.hProcess);
            }
        } finally {
            // Refused while a thread of the command still uses the desktop
            // (a program it left running); the desktop then goes when the
            // last one ends.
            CloseDesktop(desktop);
        }
    }
}
'@

# The program's full path, so CreateProcessW searches nothing.
$command = Get-Command -Name $Program -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1
if ($null -eq $command) {
    [Console]::Error.WriteLine("desk_run: no program '$Program'")
    exit 2
}
$application = $command.Source
$parts = @([GuiFormsDeskRun]::Quote($application))
foreach ($argument in $Arguments) {
    $parts += [GuiFormsDeskRun]::Quote($argument)
}
$desktopName = 'gui_forms_tests_' + $PID
$code = [GuiFormsDeskRun]::Run($application, ($parts -join ' '), $desktopName)
exit $code
