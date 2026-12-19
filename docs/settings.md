# Installed settings

Setup, the launcher and the native Explorer command share the
`blender_explorer_settings` CMake target. Each process constructs a
`SettingsStore` with the absolute path to the installed extension directory.
Setup calls `InitializeAfterProbe` with a callback that returns the discovered
extensions after a successful Blender probe. An empty result vector is a valid
allowlist. An absent result means the probe failed.

Explorer calls `Read()` for each menu request and uses
`Settings::SupportsExtension` for the selected file's suffix. Setup and the
launcher can display `SettingsReadResult::repairMessage` so the user can repair
the file outside Explorer. After probing a replacement executable, the launcher
calls `UpdateExecutablePath`. That update keeps the format array and unknown
JSON fields. If the user is editing malformed JSON, the launcher can display the
exception message and let the user repair the file and retry.

`settings.json` is the editable file. The store keeps the last successfully
validated contents in `settings.last-valid.json`. The original file remains
available for repair if an edit is malformed. `settings.lock` coordinates app
processes. `settings.tmp` stages atomic replacements and may remain after an
interruption. The installer can remove these app-owned files on uninstall.

## Release verification

The build embeds `schemas/settings.schema.json` into the native library. Runtime
validation reads that embedded schema with no network access. The `$schema` URL
written to installed settings is the GitHub blob page for readers.

After publishing the release commit to `Master`, verify the exact branch and
path with GitHub CLI. The second command must return the same Git blob SHA as
the local schema at the release commit.

```powershell
gh api repos/GageSorrell/BlenderExplorerExtension/branches/Master --jq .name
gh api 'repos/GageSorrell/BlenderExplorerExtension/contents/schemas/settings.schema.json?ref=Master' --jq .sha
git rev-parse HEAD:schemas/settings.schema.json
```
