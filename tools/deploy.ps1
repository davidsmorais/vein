#Requires -Version 7.0
<#
.SYNOPSIS
Publishes VeinExplorer to the GitHub release of a tag.

.DESCRIPTION
Starts the Release workflow on GitHub Actions and waits for its end. The workflow builds
VeinExplorer.exe, its installer and the macOS package from the tag. Then it adds them to the release of
that tag, with SHA256SUMS.txt and CHANGELOG.md. The changelog entry of the tag becomes the release notes.
The workflow reads the changelog from main. If you run this script again, it replaces the files.

This script does not build on your computer. Install the GitHub CLI (gh) and sign in first.

.PARAMETER Tag
The tag to release. GitHub must have this tag. The default is v and the version in package.blood.

.PARAMETER DryRun
Does the checks, but does not start the workflow.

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
    if ($LASTEXITCODE) { throw "gh $args was not successful." }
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
    if ($manifest -notmatch 'version:\s*"([^"]+)"') { throw 'package.blood does not contain a version. Use -Tag.' }
    $Tag = "v$($Matches[1])"
}

# The runner sees only the contents of GitHub. Thus, do the check there and not in this checkout.
gh api "repos/$repo/git/ref/tags/$Tag" --silent
if ($LASTEXITCODE) { throw "GitHub does not have the tag $Tag. Push the tag first: git push origin $Tag" }

$version = $Tag -replace '^v'
$changelog = Invoke-Gh api "repos/$repo/contents/CHANGELOG.md?ref=main" -H 'Accept: application/vnd.github.raw+json'
if (-not ($changelog -match "^## \[$([regex]::Escape($version))\]")) {
    throw "CHANGELOG.md on main does not contain a [$version] entry. Add the entry, commit and push. Then run this script again."
}

if ($DryRun) {
    "Checks passed. Without -DryRun this starts $workflow and $archWorkflow on $repo for tag $Tag."
    return
}

# Run ids only increase. Thus, our runs are the matching runs that are newer than the latest ones before the start.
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
    throw "The $ForWorkflow run did not start. Go to https://github.com/$repo/actions"
}

$run = Find-Run $workflow "Release $Tag" $previous
gh run watch $run.databaseId --repo $repo --exit-status --interval 15
if ($LASTEXITCODE) {
    throw "The release was not successful. Read the log: gh run view $($run.databaseId) --repo $repo --log-failed"
}

$archRun = Find-Run $archWorkflow "Deploy Arch Linux $Tag" $archPrevious
gh run watch $archRun.databaseId --repo $repo --exit-status --interval 15
if ($LASTEXITCODE) {
    throw "The Arch Linux deploy was not successful. Read the log: gh run view $($archRun.databaseId) --repo $repo --log-failed"
}

Invoke-Gh release view $Tag --repo $repo --json url --jq '.url'
