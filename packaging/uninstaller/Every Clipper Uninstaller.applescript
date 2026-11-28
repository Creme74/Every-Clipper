-- SPDX-License-Identifier: GPL-3.0-or-later
-- Copyright (C) 2026 Anotr Fuckn Plugn
--
-- "Every Clipper Uninstaller" app, installed in /Applications/Anotr Fuckn Plugn
-- (the folder shared by the uninstallers of all Anotr Fuckn Plugn plugins).
-- package.sh compiles it with osacompile and puts uninstall.sh in its Resources.
-- (Plain ASCII on purpose.)

set dialogTitle to "Every Clipper Uninstaller"
set question to "Remove Every Clipper from this Mac?" & return & return & "This removes the Audio Unit, the VST3 and this uninstaller. Your DAW projects and the other Anotr Fuckn Plugn plugins are not touched."
display dialog question with title dialogTitle buttons {"Cancel", "Uninstall"} default button "Uninstall" cancel button "Cancel" with icon caution

set scriptPath to (POSIX path of (path to me)) & "Contents/Resources/uninstall.sh"
set homePath to POSIX path of (path to home folder)
try
	do shell script "/bin/bash " & quoted form of scriptPath & " " & quoted form of homePath with prompt "Every Clipper needs your password to remove its files." with administrator privileges
on error errorMessage number errorNumber
	if errorNumber is -128 then return -- password dialog cancelled
	display dialog "Every Clipper could not be removed:" & return & errorMessage with title dialogTitle buttons {"OK"} default button "OK" with icon stop
	return
end try

display dialog "Every Clipper has been removed." & return & return & "If your DAW is open, quit and reopen it." with title dialogTitle buttons {"OK"} default button "OK"
