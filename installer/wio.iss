; SPDX-License-Identifier: GPL-2.0-or-later
[Setup]
AppId=itscherryade.wio
AppName=wio
AppVersion={#Revision}
AppPublisher=itscherryade
AppPublisherURL=https://github.com/itscherryade/wio
DefaultDirName={localappdata}\Programs\wio
DisableDirPage=yes
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
ArchitecturesAllowed=x64
ChangesEnvironment=yes
OutputBaseFilename=wio-setup-x64
Compression=lzma2
WizardStyle=modern
UninstallDisplayIcon={app}\wio.exe

[Files]
Source: "{#Bundle}\wio.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#Bundle}\source.zip"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#Bundle}\README.md"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#Bundle}\REVISION"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#Bundle}\AUTHORS"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#Bundle}\LICENSE"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#Bundle}\COPYING"; DestDir: "{app}"; Flags: ignoreversion

[Code]
const
  StateKey = 'Software\itscherryade\wio';

function ReadPath(var Value: String): Boolean;
begin
  Value := '';
  Result := not RegValueExists(HKCU, 'Environment', 'Path') or
    RegQueryStringValue(HKCU, 'Environment', 'Path', Value);
end;

procedure CurStepChanged(Step: TSetupStep);
var
  Value, Folder: String;
begin
  if Step <> ssPostInstall then Exit;
  Folder := ExpandConstant('{app}');
  if not ReadPath(Value) then RaiseException('Cannot read the user PATH.');
  if Pos(';' + Lowercase(Folder) + ';', ';' + Lowercase(Value) + ';') > 0 then Exit;
  if Value <> '' then Value := Value + ';';
  if not RegWriteExpandStringValue(HKCU, 'Environment', 'Path', Value + Folder) then
    RaiseException('Cannot update the user PATH.');
  RegWriteStringValue(HKCU, StateKey, 'AddedPath', Folder);
end;

procedure CurUninstallStepChanged(Step: TUninstallStep);
var
  Value, Folder: String;
  Index: Integer;
begin
  if Step <> usUninstall then Exit;
  if not RegQueryStringValue(HKCU, StateKey, 'AddedPath', Folder) then Exit;
  if not ReadPath(Value) then Exit;
  Index := Pos(';' + Lowercase(Folder) + ';', ';' + Lowercase(Value) + ';');
  if Index > 0 then begin
    if Index = 1 then Delete(Value, 1, Length(Folder) + 1)
    else Delete(Value, Index - 1, Length(Folder) + 1);
    if not RegWriteExpandStringValue(HKCU, 'Environment', 'Path', Value) then Exit;
  end;
  RegDeleteValue(HKCU, StateKey, 'AddedPath');
  RegDeleteKeyIfEmpty(HKCU, StateKey);
end;
