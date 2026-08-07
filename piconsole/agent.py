#!/usr/bin/env python3
"""
agent.py — generate games for the piconsole ABI.

For each requested game it asks Claude Code for a single-file C game, runs
it through the deterministic headless validator (tools/runner.c), and if it
fails, resumes the same session with the exact diagnostic and asks for a fix —
up to MAX_FIX_ATTEMPTS times. Only games that pass are saved.

Run:
    python3 agent.py "prompt for game 1" "prompt for game 2" ...
"""
import os, re, sys, json, subprocess, tempfile, pathlib

REPO = pathlib.Path(__file__).resolve().parent
MAX_FIX_ATTEMPTS = 4
CORE = ["engine/core/draw.c", "engine/core/input.c", "engine/core/glcdfont.c"]

def read(p): return (REPO / p).read_text()

SYSTEM = f"""You write games as single-file C game for a tiny game console.

Output the COMPLETE file as a single ```c code block in your reply. Do NOT create
or write any files, and do not use any tools — just return the code as text.

HARD RULES — an automated validator rejects any game that breaks these:
- Include ONLY "abi.h" plus standard C headers (e.g. <string.h>). Never SDL, the
  Pico SDK, or any engine header (draw.h, input.h, loop.h, platform.h).
- Export exactly one non-static symbol: `const game_api_t *get_game(void)`.
  Everything else in the file is static.
- No dynamic allocation: no malloc/calloc/realloc/free. All state lives in static
  storage sized at compile time.
- No floating point in update logic. Integer math only.
- `update(const input_state_t*)` is a deterministic function of state + input. Any
  randomness uses an internal PRNG whose state lives in your static state, seeded
  once in init() from console->millis().
- Draw ONLY through the console_api function pointers received in init()
  (clear/rect/shape/text). Pixels are RGB565. Framebuffer is at most 240x240.
- All gameplay constants as named #defines at the top of the file.
- Keep all drawing inside the framebuffer bounds.
- Set abi_version = VERSION, a title, and width/height <= 240.

The ABI target:

{read('abi.h')}

A complete, working example game — match its structure and discipline:

{read('games/snake.c')}
"""

FORBIDDEN = ("SDL", "pico/", "engine/", "platform.h", "loop.h", '"draw.h"', '"input.h"')
ALLOC = re.compile(r'\b(malloc|calloc|realloc|free)\s*\(')

def extract_code(text):
    blocks = re.findall(r"```c\s*(.*?)```", text, re.S)
    if not blocks:
        raise ValueError("no ```c code block found in the model output")
    return blocks[-1].strip() + "\n"

def lint(src):
    for bad in FORBIDDEN:
        if bad in src:
            return f"forbidden include/reference '{bad}'. Include only abi.h and standard C headers."
    if ALLOC.search(src):
        return "dynamic allocation is not allowed. All state must be static, sized at compile time."
    if "get_game" not in src:
        return "missing the required export: const game_t *get_game(void)."
    return None

def validate(src, seed=1, frames=6000):
    """Returns (ok, diagnostic). The diagnostic is what gets fed back to the model."""
    err = lint(src)
    if err:
        return False, "LINT: " + err
    with tempfile.TemporaryDirectory() as d:
        cand = os.path.join(d, "cand.c")
        exe  = os.path.join(d, "val")
        open(cand, "w").write(src)
        cc = ["cc", "-I.", "-Iengine/core",
              "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
              "-fno-omit-frame-pointer", "-g", "-O1",
              "tools/runner.c", cand, *CORE, "-o", exe]
        r = subprocess.run(cc, cwd=REPO, capture_output=True, text=True)
        if r.returncode != 0:
            return False, "COMPILE ERROR:\n" + r.stderr.strip()
        try:
            run = subprocess.run([exe, str(seed), str(frames)], cwd=REPO,
                                 capture_output=True, text=True, timeout=60,
                                 env={**os.environ, "ASAN_OPTIONS": "detect_leaks=0"})
        except subprocess.TimeoutExpired:
            return False, "TIMEOUT: update()/render() never finished — likely an infinite loop."
        out = (run.stdout + run.stderr).strip()
        if run.returncode != 0 or run.stdout.startswith("FAIL"):
            return False, "RUNTIME FAILURE:\n" + out
        return True, out

def claude_generate(prompt, session=None, system=None):
    """One call to Claude Code in print mode. Returns (text, session_id)."""
    cmd = ["claude", "-p", prompt, "--output-format", "json",
           "--allowedTools", "", "--max-turns", "1"]   # pure text generation, no tools
    if session: cmd += ["--resume", session]           # continue same convo for fixes
    if system:  cmd += ["--append-system-prompt", system]
    r = subprocess.run(cmd, cwd=REPO, capture_output=True, text=True, timeout=180)
    if r.returncode != 0:
        raise RuntimeError("claude -p failed:\n" + (r.stderr or r.stdout))
    data = json.loads(r.stdout)
    # If these KeyError, run `claude -p "hi" --output-format json | jq` and adjust field names.
    return data["result"], data["session_id"]

def generate(request):
    text, session = claude_generate(f"Write a game: {request}", system=SYSTEM)
    diag = ""
    for attempt in range(1, MAX_FIX_ATTEMPTS + 1):
        try:
            src = extract_code(text)
            ok, diag = validate(src)
            if ok:
                return src, attempt, diag
        except ValueError:
            diag = "no ```c block found. Return the full file in one ```c block."
        if attempt == MAX_FIX_ATTEMPTS:
            return None, attempt, diag
        print(f"  attempt {attempt} rejected:\n    " + diag.replace("\n", "\n    ")[:1400])
        text, session = claude_generate(
            "The validator rejected that. Fix the cause below and return the COMPLETE "
            f"file again in one ```c block.\n\n{diag}", session=session)
    return None, MAX_FIX_ATTEMPTS, diag

def save(name, src):
    d = REPO / "games" / name
    d.mkdir(parents=True, exist_ok=True)
    (d / f"{name}.c").write_text(src)
    (REPO / "build").mkdir(exist_ok=True)
    subprocess.run(["cc", "-I.", "-shared", "-fPIC",
                    str(d / f"{name}.c"), "-o", str(REPO / "build" / f"{name}.so")],
                   cwd=REPO, check=True)   # the shipping artifact the host loads

if __name__ == "__main__":
    if os.environ.get("ANTHROPIC_API_KEY"):
        print("warning: ANTHROPIC_API_KEY is set — Claude Code will bill per-token "
              "instead of using your subscription. `unset ANTHROPIC_API_KEY` first.\n")
    requests = sys.argv[1:]
    for req in requests:
        name = re.sub(r'[^a-z0-9]+', '_', req.lower()).strip('_')[:20] or "game"
        print(f"[{name}] generating: {req}")
        src, tries, diag = generate(req)
        if src:
            save(name, src)
            print(f"[{name}] PASS in {tries} attempt(s) -> games/{name}/{name}.c + build/{name}.so\n")
        else:
            print(f"[{name}] gave up after {tries} attempts. last diagnostic:\n{diag}\n")