# GitLab mirror

GitHub is the source of truth. `https://gitlab.com/OpenGinkgo/<repo>` is a **read-only copy**,
kept in sync by `.github/workflows/mirror-gitlab.yml` (the same file in both repositories).

The mirror carries git refs only (branches and tags). **Releases and CI artifacts stay on GitHub**;
the Ubuntu Touch build downloads the kernel from the GitHub release, not from GitLab.

## How it works

| Trigger | What is sent |
| --- | --- |
| push to any branch or tag | only that ref (`git push --force <ref>:<ref>`) |
| branch or tag deleted | that one ref is deleted on GitLab (skipped if it is not there) |
| every day at 06:23 UTC, or *Run workflow* | everything: all branches and tags, pruning refs that no longer exist on GitHub |

The daily full sync is a safety net. Tags created by another workflow with `GITHUB_TOKEN`
(for example the rolling `continuous` tag of the kernel release) do not trigger workflows, so only
the full sync carries them over.

## Why it is not the one-liner found in many tutorials

A common snippet runs `git push --force --prune ... '+refs/remotes/origin/*:refs/heads/*'` on every
push. `actions/checkout` fetches **only the branch that triggered the run**, so `--prune` sees
every other branch and tag as "gone" and deletes them on GitLab. **[offline]** reproduced with local
repositories: a push to `dev` deleted `main` and the tag `v0.1.0` on the mirror. The workflow here
only prunes from a complete clone and refuses to prune from a shallow or empty one.

## One-time setup

1. GitLab: create a token with the `write_repository` scope and the **Maintainer** role. A group
   access token for `OpenGinkgo` (Group > Settings > Access tokens) is better than a personal token
   because it does not depend on one person's account; use a personal token if the plan does not
   offer group tokens.
2. GitHub: *OpenGinkgo > Settings > Secrets and variables > Actions > New organization secret*,
   name `GITLAB_TOKEN`, access to the two repositories (or all).
3. GitLab, each project: *Settings > Repository > Protected branches*, enable **Allowed to force
   push** for `main` (and for `dev` if it is protected). The mirror overwrites refs on purpose.
4. Optional: lock the GitLab side so nobody pushes there by mistake (anything pushed to GitLab is
   overwritten by the next sync).

## Testing

1. Push a commit to `dev`. In the *Actions* tab the run *Mirror to GitLab* must be green.
2. On GitLab, the same commit hash must show on `dev`; `main` and the tags must still be there.
3. First full run: *Actions > Mirror to GitLab > Run workflow*. For the kernel repository it clones
   the whole history, so expect a few minutes.

## Limits

- A push sends only the new objects if GitLab's old tip is within the last 50 commits of the
  pushed branch; otherwise it sends a full snapshot of the tree (slow for the kernel, still correct).
- If a run fails, the next push or the daily full sync repairs it.
- Pull requests, issues and releases are not mirrored.
