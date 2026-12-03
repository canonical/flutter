---
name: canonical-pr-lander
description: >
  Re-shepherd every open flutter/flutter PR the current user has approved: re-approve after
  unsubstantive pushes, re-attach CICD/autosubmit, triage CI failures (rebase or re-run when the PR
  is not at fault), ask authors to resolve merge conflicts, and print a report.

  When to use:
  - Only when the user runs /canonical-pr-lander or explicitly asks to shepherd the PRs they
    have approved (for example via the `canonical-pr-lander` launcher command).

  When not to use:
  - Do not use for a single PR status check, for the user's own PRs, or for repositories other
    than flutter/flutter. Use shepherd-prs for those.
---

# Canonical PR Lander

This skill drives a Dart script that gathers facts, performs every GitHub mutation, and records
each action for the final report. **You only make two kinds of judgment call**: whether changes
since an approval are substantive, and whether a CI failure was caused by the PR.

In this document, `lander <command>` means running this from the root of the flutter checkout:

```bash
./bin/dart .agents/skills/canonical-pr-lander/scripts/canonical_pr_lander.dart <command>
```

Shell state does not persist between commands, so always spell out the full command.

## Hard Rules

1. **Every mutation goes through the script** (`reapprove`, `rebase`, `add-label`, `rerun`,
   `comment-conflicts`). Never call `gh pr review`, `gh pr edit`, `gh pr comment`, `gh api -X POST`,
   or similar directly; the report would be wrong.
2. **Never** pass `--force` to `add-label` unless the user explicitly asked for it in this session.
3. When in doubt whether a change is substantive or whether the PR caused a failure, **flag it** for
   the user instead of acting.
4. Process **every** PR printed by `collect`. Do not stop early.
5. Do not ask the user questions mid-run. Use `flag` for anything that needs their input.
6. Your final message must be the output of `lander report`, verbatim, and nothing else.

## Workflow

### 1. Start a run

```bash
lander start            # or: lander start --dry-run   (if the user asked for a dry run)
```

In a dry run the script logs what it would do without changing anything on GitHub. The rest of the
workflow is identical.

### 2. Collect facts

```bash
lander collect
```

This finds every open PR that the user approved, including approvals that were later dismissed, and
prints one block per PR. Each block contains:

* `RECOMMENDED:` deterministic steps. Run each one exactly as printed, prefixed with `lander`.
* `JUDGMENT NEEDED:` decisions you must make (sections 3 and 4).
* `NOTE:` informational text. Record it with `lander note --pr N --text "..."` only if it adds
  something beyond the status line, such as why a PR was skipped.

To refresh one PR, run `lander collect --pr N`. For the full stored facts, run
`lander show --pr N`. For the full interdiff, run `lander show --pr N --interdiff`.

Handle each PR in this order: conflicts, then approval, then CI. If a PR has merge conflicts, the
only step is `comment-conflicts`. The user's conflict comment is posted **at most once per PR**: if
they already asked (any of their comments on the PR mentioning "conflict", including ones they
wrote by hand), the recommendation is instead `flag --kind conflicts` (bring it up in the
report), and `comment-conflicts` refuses to comment again and flags the PR instead. Never post a
conflict comment any other way.

If the block shows `AWAITING APPROVAL` lines, GitHub Actions workflows on the PR's head are waiting
for a maintainer to approve them (common for first-time contributors). Approving workflows cannot be
automated. The recommendation is `flag --kind workflow-approval` so the user can click **Approve
workflows to run** on the PR. Label-only trigger workflows (Cherry-pick, Revert, Delete Bot
Branches) are ignored because their jobs are skipped anyway. CI counts as `pending` until the
workflows are approved and finish.

`autosubmit` is only ever **re-added** when it was previously applied and then removed by a bot. If
it was never applied, the script never adds it. Instead it flags the PR (`--kind autosubmit`) so the
user can add it manually.

### 3. Judgment: was the approval dismissed by a substantive change?

The script compares the PR's own diff at the approved commit with its diff at the current head (an
"interdiff"), so rebases and merges from `master` produce no noise. `identical` and
`whitespace_only` interdiffs are already handled as `RECOMMENDED: reapprove`.

For a `changed` interdiff, read the lines under `no longer in PR` and `new in PR`, plus the commit
headlines since the approval.

**Unsubstantive** means every change is one of the following:

* Formatting or whitespace, including `dart format` or `clang-format` reflows.
* Fixes for analyzer or lint findings, such as removing unused imports, adding
  `const`/`final`/type annotations, `// ignore:` comments, import sorting, or renaming a local
  variable.
* Typo or wording fixes in comments, docs, or strings that are not user-facing.
* Generated churn from syncing with `master`, such as `# PUBSPEC CHECKSUM` lines or version bumps
  made by `flutter update-packages`.
* A tiny mechanical change that exactly implements a nit the user asked for (no more than about 10
  changed lines and no change in behavior).

**Substantive** means anything else, in particular:

* Any change to control flow, logic, algorithms, public API, or error handling.
* Files added to or removed from the PR, or new dependencies.
* New or changed tests and test expectations.
* Build or CI configuration (`BUILD.gn`, `.ci.yaml`, workflows, `pubspec.yaml` dependencies).

Then act:

* Unsubstantive: `lander reapprove --pr N --reason "<one line, e.g. 'Only dart format + removed unused import since approval'>"`.
  The script approves, re-adds `CICD`, and re-adds `autosubmit` **only** if it was there before (that
  is, it was removed by a bot). Otherwise (including when autosubmit was never applied) it flags the
  PR so the user can add `autosubmit` manually.
* Substantive, or the interdiff is `unavailable` and `gh pr diff N` does not settle it:
  `lander flag --pr N --kind review --reason "<what changed, in one line>"`. Take no CI action on
  that PR.
* Manually dismissed approvals are pre-flagged by `RECOMMENDED: flag ...`. Never re-approve them.

### 4. Judgment: who caused the CI failure?

This applies only to PRs whose approval is active, or that you just re-approved. If the `CICD` label
was missing, the recommendation adds it. CI is then evaluated on the next run, so do nothing else
for that PR.

For each `FAIL` line:

| Failure | Attribution |
| --- | --- |
| LUCI `Infra Failure`, or summary mentions checkout/fetch failure, `Task timed out`, bot/device lost, cancelled build | **Not the PR** |
| `[status] flutter-gold` | **PR**: flag `ci` "Golden changes need triage: <url>" |
| `[check] Google testing` (flutter-roll-on-borg) | Cannot be inspected: flag `ci` "Google testing failed" |
| `[check] cla/google` | **PR**: flag `ci` "CLA not signed" |
| Anything else | Read the log (below) and decide |

Each `FAIL` line shows the source (`luci`, `check`, `status`, or `github-actions`), the job, its status,
the attempt number, and a URL. GitHub Actions failures also include `runId=`. LUCI failures list
each `build` and its failing `step "…" log: <url>` lines. To read a failing LUCI step, use its
`log:` URL:

```bash
lander log --url "<log url>" --grep "error|fail|exception|\[E\]" --context 3
lander log --url "<log url>" --lines 200
```

For GitHub Actions jobs, use `gh run view --job <jobId> -R flutter/flutter --log-failed | tail -100`
(the job ID is the last path segment of the failure URL). The `dashboard log analysis:` line, when
present, is an AI summary from the Flutter dashboard. Treat it as a hint, not as proof.

* **PR caused it** if the failure is in code, tests, or goldens the PR touches, or is a compile,
  analyzer, or format error in the PR's files (compare with `gh pr diff N --name-only -R flutter/flutter`).
* **Not the PR** if the failure is in an unrelated area, is a timeout or hang, or is a known flake
  (`gh search issues --repo flutter/flutter "<test or builder name>" --label "c: flake" --state open`),
  or if the same builder is also red on `master` (`tree-status` red is only a hint).

Then act:

* **Any failure caused by the PR:** `lander flag --pr N --kind ci --reason "<builder>: <one-line cause>"`.
  Take no other CI action on that PR.
* **All failures not caused by the PR:**
  * Rebase if `Base:` says `STALE` (older than 7 days, which the auto-submit bot rejects), or if
    the failure is already fixed or reverted on `master`:
    `lander rebase --pr N --reason "<why>"`. The script rebases onto `master`, waits for the bot
    to strip `CICD`, then re-approves if the push dismissed the approval, re-adds `CICD`, and applies
    the autosubmit policy from section 3. If it cannot rebase (conflicts, or no maintainer push
    access), it flags the PR.
  * Otherwise, re-run without rebasing:
    * GitHub Actions failure: `lander rerun --pr N --run-id <runId> --reason "<why>"`. The script
      flags instead if the run was already retried.
    * LUCI failure: LUCI re-runs need a signed-in dashboard session and cannot be automated, so
      use `lander flag --pr N --kind manual-rerun --reason "Re-run <job names> (not caused by the PR: <why>): <dashboard url>"`.
      If the job's `attempt` is 2 or more, use `--kind ci` with "failed again after a re-run".
  * After a GitHub Actions `rerun` (not after `rebase`, which already re-attaches labels), run
    `lander add-label --pr N --label autosubmit --reason "<why>"`. The script only adds it if
    autosubmit was previously present and removed by a bot, and otherwise flags the PR so the user
    can add it manually. Skip this after flagging a LUCI failure for a manual re-run, because the
    bot would remove the label again.

### 5. Report

```bash
lander report
```

This prints **Needs your attention** first, then **Actions taken** (a timestamped table of every
mutation with links), then **Other notes**. It also saves the report to `report.md` in the run
directory. Reply with that output verbatim.

## Running It

* In Copilot CLI, from the flutter checkout, run `/canonical-pr-lander` (add "dry run" to avoid
  making changes).
* From any shell, use a launcher such as
  `copilot -C <flutter checkout> --autopilot --allow-tool='shell(./bin/dart:*)' -i "/canonical-pr-lander"`.
  Use `-p` instead of `-i` to run headless and print only the report.

Run state is stored under `~/.local/state/canonical_pr_lander/runs/<timestamp>/`
(`PR_LANDER_STATE_DIR` overrides the location), so you can audit past runs.

## Background

* GitHub automatically dismisses approvals when commits are pushed. `flutter-dashboard[bot]`
  removes `CICD` on every push, and `auto-submit[bot]` removes `autosubmit` (with a comment) when
  checks fail, the base is more than 7 days old, or a third-party PR has fewer than 2 team
  approvals.
* LUCI presubmit results come from the public `flutter-dashboard` API
  (`/api/public/get-presubmit-guard`, `/api/public/get-presubmit-job`) and from Buildbucket.
* Workflows awaiting approval are the latest run per workflow on the head SHA whose conclusion is
  `action_required` (`GET /repos/flutter/flutter/actions/runs?head_sha=...`).
* Rebasing uses the GraphQL `updatePullRequestBranch(updateMethod: REBASE)` mutation. If GitHub
  rejects it because the PR touches workflow files, ask the user to run
  `gh auth refresh -h github.com -s workflow`.
