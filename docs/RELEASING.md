# Building and releasing

## Local pipeline (same as CI)

```powershell
.\build\ci.ps1
```

Builds the 32-bit DLL, runs the unit tests, then writes `out\dist\CoCFix-<version>.zip` (with `Engine\dinput8.dll`, README and settings reference), builds `out\dist\CoCFix-<version>-setup.exe`, runs the installer tests (`tests\installer\run_all.ps1`) and writes `out\dist\SHA256SUMS.txt` with one `<sha256>  <file name>` line for the zip and one for the setup exe. The script reads the file back the way the installer's update check does and fails when a hash is not found. The same pipeline can run in stages: `-Stage Build` (DLL and unit tests, leaves `out\build\dinput8.dll`), `-Stage Package -DllPath <dll>` (zip, setup exe and installer tests around that DLL) and `-Stage Hash` (checksums over the zip and setup exe already in `out\dist`). Without `-Stage` all three run in order; `-SkipBuild` reuses an existing `out\build`. It needs Visual Studio's C++ tools, CMake and Inno Setup 6 (installed with Chocolatey when missing), but no game install.

## Development builds

A build that is not a release shows the next version with a marker in the log, the settings window and crash reports: `1.2.0-pr5.1a2b3c4` from a pull request, `1.2.0-dev.1a2b3c4` otherwise (`-dirty` is added for uncommitted changes). The CI artifact carries the same name. The DLL's version resource and the file names inside the artifact keep `COCFIX_VERSION`, which the installer relies on. The next version is what `release.ps1` would pick, or the next patch when git-cliff is not installed.

## Commit messages

Use [Conventional Commits](https://www.conventionalcommits.org): `feat(audio): add speaker choice`, `fix: crash on alt-tab`, `feat!: ...` for a breaking change. `feat` bumps the minor version and `fix` the patch. `chore`, `ci`, `build`, `test` and `refactor` stay out of the release notes.

## Cutting a release

```powershell
winget install --id orhun.git-cliff -e    # once; add --scope machine from an elevated shell
.\build\release.ps1            # dry run: next version and notes
.\build\release.ps1 -Apply     # bump COCFIX_VERSION, update CHANGELOG.md, commit, tag
git push origin master --follow-tags
```

`release.ps1` needs the previous release tag (`v*`) in the repository to work out the next version and stops with a message when there is none.

Pushing a `v*` tag runs `.github/workflows/release.yml`. Its jobs are `build` (DLL and unit tests), `sign-dll` (only when signing is enabled), `package` (zip, setup exe, installer tests), `sign-installer` (only when signing is enabled) and `publish`, which writes `SHA256SUMS.txt` over the final files and creates a GitHub release with three assets and the generated notes: `CoCFix-<version>.zip`, `CoCFix-<version>-setup.exe` and `SHA256SUMS.txt`. The installer's update check looks for exactly the setup exe and `SHA256SUMS.txt` names in the latest release, so they must not be renamed. Release tags must be `vMAJOR.MINOR.PATCH`; a tag with a suffix (`v1.0.0-beta1`) is ignored by the update check.

## Code signing

Releases are prepared for Authenticode signing through [SignPath](https://signpath.io) (the free SignPath Foundation program for open-source projects). Nothing changes until the repository variable `SIGNPATH_ENABLED` is `true`: with it unset, the two `sign-*` jobs are skipped and the unsigned DLL and setup exe are released as before. Signing is not active yet, and no page of the project claims it is.

### What signing changes in the pipeline

1. `build` uploads the unsigned `dinput8.dll` as an artifact.
2. `sign-dll` uploads it again (`actions/upload-artifact` v4 or later is required by SignPath), submits a signing request with `signpath/github-action-submit-signing-request@v3` and downloads the signed DLL.
3. `package` builds the zip and the setup exe around the signed DLL (the unsigned one when signing is off), so the zip and the installer carry the same file, and runs the installer tests against it. With signing on it also checks that the signature is valid and the version resource still says `ProductName` `CoCFix`.
4. `sign-installer` signs the setup exe the same way.
5. `publish` writes `SHA256SUMS.txt` over the zip and the final (signed) setup exe, so the installer's update check verifies the signed file, and creates the release.

A signing request that is rejected, times out or fails stops the release; it never falls back to unsigned files when `SIGNPATH_ENABLED` is `true`.

### Enabling it (after SignPath approves the project)

In the repository settings, under Secrets and variables, Actions:

| Kind | Name | Value |
|---|---|---|
| Secret | `SIGNPATH_API_TOKEN` | API token of a SignPath user with submitter permission on the project |
| Variable | `SIGNPATH_ORGANIZATION_ID` | SignPath organization ID |
| Variable | `SIGNPATH_PROJECT_SLUG` | SignPath project slug |
| Variable | `SIGNPATH_SIGNING_POLICY_SLUG` | Signing policy slug (the release-signing policy) |
| Variable | `SIGNPATH_ARTIFACT_CONFIG_DLL_SLUG` | Slug of the artifact configuration for `dinput8.dll` (first XML below) |
| Variable | `SIGNPATH_ARTIFACT_CONFIG_INSTALLER_SLUG` | Slug of the artifact configuration for the setup exe (second XML below) |
| Variable | `SIGNPATH_ENABLED` | `true` to turn signing on; delete or set anything else to turn it off |

`sign-dll` passes the first slug and `sign-installer` the second as `artifact-configuration-slug`, because one configuration cannot match both files.

### Artifact configurations

Configurations live in the SignPath web interface, not in the repository. The pipeline uploads one file per signing request, and `actions/upload-artifact` stores it inside a ZIP, so each configuration needs a `<zip-file>` root. DLL:

```xml
<artifact-configuration xmlns="http://signpath.io/artifact-configuration/v1">
  <zip-file>
    <pe-file path="dinput8.dll" product-name="CoCFix">
      <authenticode-sign/>
    </pe-file>
  </zip-file>
</artifact-configuration>
```

Setup exe (the file name carries the version):

```xml
<artifact-configuration xmlns="http://signpath.io/artifact-configuration/v1">
  <zip-file>
    <pe-file path="CoCFix-*-setup.exe" product-name="CoCFix">
      <authenticode-sign/>
    </pe-file>
  </zip-file>
</artifact-configuration>
```

The `product-name` attribute makes SignPath refuse a binary whose version resource does not say `CoCFix`. The DLL gets the value from `src\platform\dinput8.rc`; the setup exe from the `VersionInfo*` directives in `installer\cocfix.iss` (`tests\installer\test_install.ps1` reads them back).

### Approval and timing

Every release needs a manual approval in SignPath, for each of the two requests, by an approver who has multi-factor authentication enabled. The workflow waits for the result: `wait-for-completion-timeout-in-seconds` is 21000 (5 h 50 min) instead of the 600 s default, because GitHub-hosted jobs stop after 6 hours. A request that is not approved in that time fails the job; run the workflow again after approving or re-trigger it. Re-running a failed sign job submits a new signing request with a new artifact, so earlier approvals do not carry over. The runner is occupied while it waits.

### What stays manual

- Applying to SignPath, creating the project, signing policies and artifact configurations, and adding approvers.
- Approving each request in SignPath.
- Setting the secret and variables above, and publishing the code signing policy text (draft in `docs\superpowers\drafts\code-signing-policy.md`) on the home page, the README and the download page once SignPath has approved the project.
- Checking the first signed release by hand (signature details on both files, SmartScreen behaviour).

## Trying the workflows offline

Docker Desktop must be in Linux-container mode. [`act`](https://github.com/nektos/act) runs the Linux job (`commits`):

```powershell
act -j commits
```

The Windows job can't run in `act` (it needs MSVC), so test that part with `.\build\ci.ps1`. `.actrc` maps `ubuntu-latest` to a full image.
