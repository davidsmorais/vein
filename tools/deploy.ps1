#Requires -Version 7.0
<#
.SYNOPSIS
Publishes VeinExplorer to a tagged GitHub release.

.DESCRIPTION
Starts the Release workflow on GitHub Actions and waits for it. The workflow builds
VeinExplorer.exe, its installer and the macOS package from the tag and attaches them to that tag's release with
SHA256SUMS.txt and CHANGELOG.md. The tag's changelog entry becomes the release notes.
The changelog is read from main. Running this again replaces the files.

Nothing is built on your machine. Needs the GitHub CLI (gh), signed in.

.PARAMETER Tag
The tag to release. It must already be on GitHub. Defaults to v and the version in package.blood.

.PARAMETER DryRun
Run the checks and stop before starting the workflow.

.EXAMPLE
./tools/deploy.ps1

.EXAMPLE
./tools/deploy.ps1 -Tag v0.5.0 -DryRun
#>
param(
    [string]$Tag,
    [switch]$DryRun
)

$ErrorActionPreference = 'Stop'
$repo = 'davidsmorais/vein'
$workflow = 'release.yml'
$archWorkflow = 'arch.yml'

function Invoke-Gh {
    $output = gh @args
    if ($LASTEXITCODE) { throw "gh $args failed." }
    $output
}

function Get-DispatchedRun([string]$ForWorkflow) {
    Invoke-Gh run list --repo $repo --workflow $ForWorkflow --event workflow_dispatch --json 'databaseId,displayTitle' |
        ConvertFrom-Json
}


if (-not (Get-Command gh -ErrorAction SilentlyContinue)) {
    throw 'The GitHub CLI (gh) is not installed: https://cli.github.com'
}

if (-not $Tag) {
    $manifest = Get-Content (Join-Path $PSScriptRoot '..' 'package.blood') -Raw
    if ($manifest -notmatch 'version:\s*"([^"]+)"') { throw 'package.blood has no version. Pass -Tag.' }
    $Tag = "v$($Matches[1])"
}

# The runner only sees what is on GitHub, so check there rather than in this checkout.
gh api "repos/$repo/git/ref/tags/$Tag" --silent
if ($LASTEXITCODE) { throw "Tag $Tag was not found on GitHub. Push it first: git push origin $Tag" }

$version = $Tag -replace '^v'
$changelog = Invoke-Gh api "repos/$repo/contents/CHANGELOG.md?ref=main" -H 'Accept: application/vnd.github.raw+json'
if (-not ($changelog -match "^## \[$([regex]::Escape($version))\]")) {
    throw "CHANGELOG.md on main has no [$version] entry. Add it, commit and push, then run this again."
}

if ($DryRun) {
    "Checks passed. Without -DryRun this starts $workflow and $archWorkflow on $repo for tag $Tag."
    return
}

# Run ids only increase, so ours are the matching runs newer than the latest ones before we started.
$previous = [long](Get-DispatchedRun $workflow | Measure-Object databaseId -Maximum).Maximum
$archPrevious = [long](Get-DispatchedRun $archWorkflow | Measure-Object databaseId -Maximum).Maximum
Invoke-Gh workflow run $workflow --repo $repo --ref main -f "tag=$Tag"
Invoke-Gh workflow run $archWorkflow --repo $repo --ref main -f "tag=$Tag"

function Find-Run([string]$ForWorkflow, [string]$Title, [long]$After) {
    foreach ($attempt in 1..30) {
        Start-Sleep -Seconds 2
        $found = Get-DispatchedRun $ForWorkflow |
            Where-Object { $_.databaseId -gt $After -and $_.displayTitle -eq $Title } |
            Select-Object -First 1
        if ($found) { return $found }
    }
    throw "The $ForWorkflow run did not show up. Check https://github.com/$repo/actions"
}

$run = Find-Run $workflow "Release $Tag" $previous
gh run watch $run.databaseId --repo $repo --exit-status --interval 15
if ($LASTEXITCODE) {
    throw "The release failed. See the log: gh run view $($run.databaseId) --repo $repo --log-failed"
}

$archRun = Find-Run $archWorkflow "Deploy Arch Linux $Tag" $archPrevious
gh run watch $archRun.databaseId --repo $repo --exit-status --interval 15
if ($LASTEXITCODE) {
    throw "The Arch Linux deploy failed. See the log: gh run view $($archRun.databaseId) --repo $repo --log-failed"
}

Invoke-Gh release view $Tag --repo $repo --json url --jq '.url'
