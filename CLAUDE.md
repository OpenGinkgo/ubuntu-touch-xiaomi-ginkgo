# AI assistance

This project was built together with Claude (Anthropic), used through Claude Code.

## What Claude did here

- Wrote and reviewed the build scripts, the CI workflows, the boot image layout and the DTB/dtbo tooling.
- Designed the bisect experiments that found the DTB/dtbo pairing rule.
- Analysed boot logs (pstore, journal) and found why the first userland boots reset.
- Wrote the documentation in `docs/`.

Every claim about the real device was tested by the maintainers on a Redmi Note 8: Claude cannot
touch the hardware. Anything not tagged **[device]** in `docs/` is a reading of logs or source code,
or a hypothesis. See the evidence levels in [docs/README.md](docs/README.md).

## Credit in the git history

Commits made with Claude's help may end with these trailers:

```
Co-Authored-By: Claude Sonnet 5.5 <noreply@anthropic.com>
Claude-Session: https://claude.ai/code/session_01QkwDE7bZAyPzAtKivkMgeJ
```

The session link opens only for the account that owns the session.

## Notes for AI-assisted sessions

- Keep the evidence tags (**[device]**, **[offline]**, **[source]**, **[hypothesis]**) when editing docs.
- Never treat something as certain until it has been seen on the device.
- Code and documentation are written in English and kept clean; one document per subject.
- Work lands on the `dev` branch first; the maintainers merge to `main`.
