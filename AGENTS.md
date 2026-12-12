# Wio contribution workflow

- Find or open a GitHub issue for each feature or fix before starting. Update the issue as the scope changes.
- Work on a branch. Keep each commit focused on one change and include its issue number.
- Run the Windows build and tests with .\build.ps1 -Test. Report any hardware checks that could not run.
- Open a pull request with closing references for each completed issue and a summary of verification.
- Merge automatically after verification and required checks pass. Preserve the individual commits. Respect branch protections and confirm that the issues closed.
- Keep releases and repository visibility separate from routine merges.
- Before closing an issue or merging or closing a PR, post a solution comment on each affected issue and on the PR itself. Explain the result, how to use or verify it, relevant commits and any remaining limitations. If unresolved, explain the disposition honestly.
- Maintain SECURITY.md, private reporting and protected main. Preserve the PR and required-check rules. Keep CI permissions minimal. Handle security reports privately and omit sensitive details from public issue and PR replies.
- Only @itscherryade may personally authorize a PR through the owner-approval environment. Never approve for the owner. Merge only after that authorization and all required checks succeed.
