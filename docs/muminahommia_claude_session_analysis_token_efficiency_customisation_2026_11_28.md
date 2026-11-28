# Claude session analysis: token use and customisation ideas (2026-11-28)

Source: the 26 sessions in `C:\Users\Meh\.claude\projects\C--Users-Meh-Desktop-Projects-muminahommia\` (22-28 Nov 2026), all run from the Claude desktop app. Rerun with:
`python C:\Users\Meh\Desktop\Projects\_Generic\Claude_information\claude_code\analyze_claude_sessions_token_usage_tool_patterns_per_project.py C--Users-Meh-Desktop-Projects-muminahommia [--since YYYY-MM-DD]`

## Numbers

- 1886 main-thread turns (1363 Opus, 523 Sonnet). 200M cache-read tokens = **106k context per turn on average**. 5.5M cache-write, 1.8M output.
- **Floor:** the first turn of every session is already 55-63k tokens (desktop-app system prompt + tools + CLAUDE.md files), before any work.
- **Long sessions dominate:** the 9 sessions over 100 turns (`f4f6f7f7` Harri port 208, `a92b375a` image paste 163, `0a056aa9` hotkey bug 145, `267bb959` UI editor 141, `d906e781` poke/tabs 141, `882e2e07` channel tab 123, `cb746aba` audio profiles 118, `7296df05` separators 113, `7afd9f6c` input lag 104) used **149M of the 200M (75%)**. Their late turns carry 150-210k context each.
- Subagents: 395 turns, 17M tokens. One session (`7afd9f6c`) ran 4 Haiku `mumble-scout`s for 9.5M; `change-reviewer` runs cost 0.15-1.7M each, mostly reading whole diffs.
- Tools (main): Bash 303, Edit 190, Read 156, Grep 124, desktop plan/wrap-up 176, PowerShell 108, Write 35, Agent 16, AskUserQuestion 13, Skill 9.
- Tool output volume: Bash 1.0M chars (mostly `git show`/`git diff`), Read 0.87M, Grep 0.36M.

## What wastes tokens (with evidence)

1. **Compile-only build reinvented 3 times.** Sessions `f4f6f7f7`, `cb746aba`, `267bb959` each wrote their own Temp batch file (`claude_mumble\compile_objs.bat`, `claude_scratch\objs.bat`, `claude_ula\compile_only.bat`) that finds Visual Studio, sets up ninja and compiles objects without linking (because a running `mumble.exe` blocks the link and you use it live). Each took 3-6 turns, plus failures. 24 of 39 tool errors were PowerShell build attempts (`'ninja' is not recognized`, `'vswhere.exe' is not recognized`, `build_windows.bat is not recognized`).
2. **Big files read over and over.** `MainWindow.cpp` (4790 lines) was read 40 times and re-read within the same session in 9 sessions; `Settings.cpp` 5, `Log.cpp` 4. `GlobalShortcut_win.cpp` (1447 lines, ~12k tokens) was read whole twice. 130 of 156 reads already used offset/limit; the rest is re-reading the same ranges after context grew.
3. **Whole diffs in reviews.** `git show <sha>` / `git diff A..B -- MainWindow.cpp ...` outputs of 15-30k chars appear 20+ times, in both the main thread and `change-reviewer`. `d4a60c52` and two reviewers then read a 37k-char persisted tool-result file whole.
4. **Hand-rolled CRLF edit scripts.** All sources are CRLF. In 5 sessions the agent wrote a `python - <<EOF def sub(f,a,b): ... eol='\r\n' ...` helper to do multi-spot edits, re-written from scratch each time.
5. **Mumble process checks:** 28 `Get-Process mumble` calls. Needed by the ask-before-kill rule, but most builds could skip linking (see 1).

## Recommended customisation (ranked by tokens saved per effort)

1. **Add `build_windows_compile_only_no_link.bat`** at the repo root (next to `build_windows.bat`): reuses the script's VS/ninja setup, runs `ninja -j <half threads> -k 0 mumble_client_object_lib` (or given targets), prints only `error`/`FAILED` lines. Add to the `build-mumble-windows` skill: "To check a change compiles, run this first; it doesn't need Mumble closed. Full build + link only when the person wants to run it." Saves the reinvention (3-6 turns each), most build errors and most ask-to-close-Mumble round trips.
2. **Split long sessions at phase boundaries.** Add to `CLAUDE.md`: "When an investigation doc is written or a commit lands and more work remains, write Current state / Next step into the topic doc and tell the person to start a fresh session with `@docs/<doc>.md`." A 200-turn session at 150k context costs ~3x a fresh one per turn. This is the single biggest lever (75% of tokens are in long sessions).
3. **Large-file rule in `CLAUDE.md`** (one line): "`MainWindow.cpp` (4.8k lines), `Settings.cpp`, `GlobalShortcut_win.cpp`, `Log.cpp`: find the function with `grep -n 'Class::name' <file>` and Read ±60 lines; never whole; don't re-read a range already in context unless it was edited."
4. **Review diffs by file, in `change-reviewer.md` and CLAUDE.md:** "`git diff --stat` first, then `git diff -U3 -- <one file>` per file; skip `.ui` hunks unless the change is UI; for a persisted large output, `grep` the saved file instead of reading it."
5. **Small CRLF-safe multi-replace helper** `scripts/claude_multi_replace_keep_crlf.py <file> <json pairs>` (fails loudly if a search string isn't found exactly once), named in CLAUDE.md. Optional: it only saves the helper rewrite in ~1 of 5 sessions.
6. **Lower floor (optional, outside this repo):** the CLI `claude --lean-main` starts at ~16k per turn instead of the desktop app's ~58k. Only worth it for long implementation sessions where you don't need the desktop app's plan/wrap-up panel; a per-project `.claude/agents/lean-main.md` would route to `mumble-scout`, `change-reviewer` and the build skill. How: `C:\Users\Meh\Desktop\Projects\_Generic\Claude_information\claude_code\lean_main_agent_tool_usage_analysis_2026_11_28.md`.

Already working well: `mumble-scout` and `change-reviewer` are used instead of general-purpose (14 of 16 agent calls), Grep is always scoped to a path, and most reads are ranged.

## Status

Done 2026-11-28: 1 (`build_windows_compile_only_no_link.bat` + skill section), 2-3 (CLAUDE.md "Token economy"), 4 (`change-reviewer.md` step 2). Not done: 5 (CRLF helper, optional), 6 (lean-main, optional). Re-check: rerun the script with `--since 2026-11-29` after ~2 weeks and compare turns per session, re-reads of MainWindow.cpp and build errors.
