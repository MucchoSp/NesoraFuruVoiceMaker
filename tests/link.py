"""Windows integration check. Only opens private copies and never invokes Save."""
import argparse
import ctypes as c
from ctypes import wintypes as w
import json
import os
from pathlib import Path
import subprocess
import tempfile
import time
import wave

p = argparse.ArgumentParser()
p.add_argument("voice", type=Path)
p.add_argument("prosody", type=Path)
p.add_argument("root", type=Path)
p.add_argument("--windows", action="store_true")
args = p.parse_args()
vm, pm, root = (x.resolve() for x in (args.voice, args.prosody, args.root))
os.environ["NESORA_FURU_PATH"] = str(root)
startup = subprocess.STARTUPINFO()
startup.dwFlags |= subprocess.STARTF_USESHOWWINDOW
startup.wShowWindow = subprocess.SW_HIDE


def check_workers():
    draft = json.loads(original)
    draft.update(matchVoiceF0=True, f0=310, intonationScale=0)
    snapshot = work / "編集中.json"
    snapshot.write_text(json.dumps(draft), encoding="utf8")
    rules = work / "設定.json"
    script = work / "試聴.txt"
    wav = work / "voice.wav"

    def render(ms, kana=True, adjust=True, linked=True):
        text = "カ'カ？" if kana else "今日は晴れです。"
        settings = dict(duration=dict(phoneMs={"k": ms}, compensation=0))
        rules.write_text(json.dumps(settings), encoding="utf8")
        script.write_text(text, encoding="utf8")
        flag = "--synthesize-aques-preview" if kana else "--synthesize-preview"
        cmd = [vm, flag, style, script, wav, snapshot]
        if linked:
            cmd += [rules, str(int(adjust))]
        r = subprocess.run(cmd, startupinfo=startup, timeout=30)
        assert not r.returncode, (r.returncode, script.read_text(encoding="utf8"))
        with wave.open(str(wav)) as audio:
            assert audio.getframerate() == 48000 and any(audio.readframes(audio.getnframes()))
            count = audio.getnframes()
        if linked:
            job = work / "preview"
            job.write_text(json.dumps(dict(text=text, aques=kana, rules=settings,
                sound=True, adjust=adjust, dictionary=str(root/"dictionaries/open_jtalk_dic_utf_8-1.11"),
                voice=str(style/"voice.json"), voiceDraft=json.dumps(draft))), encoding="utf8")
            subprocess.run([pm, "--preview", job], startupinfo=startup, check=True, timeout=30)
            with wave.open(str(work/"preview.wav")) as audio:
                assert audio.getnframes() == count
        return count

    assert render(190) - render(90) == 9600
    render(90, kana=False, adjust=False)
    render(90, linked=False)
    render(90, kana=False, linked=False)
    print("PASS normal and AquesTalk, both workers, +200 ms, standalone HTS", flush=True)


def check_windows():
    user = c.windll.user32
    callback = c.WINFUNCTYPE(w.BOOL, w.HWND, w.LPARAM)
    processes = []

    def launch(exe, folder):
        proc = subprocess.Popen([exe, folder], startupinfo=startup)
        processes.append(proc)
        time.sleep(1.4)
        return proc

    def controls(proc):
        found = {}
        @callback
        def child(hwnd, _):
            buf = c.create_unicode_buffer(100)
            user.GetClassNameW(w.HWND(hwnd), buf, 100)
            if buf.value not in ("Button", "Edit"):
                return True
            if buf.value == "Edit":
                user.SendMessageW(w.HWND(hwnd), 13, 100, buf)
            else:
                user.GetWindowTextW(w.HWND(hwnd), buf, 100)
            if buf.value.startswith("制作器と連携") or buf.value in (
                    "200", "声の音程補正", "有声音の平均音程を基本周波数に合わせる"):
                found.setdefault(buf.value, hwnd)
            return True
        @callback
        def top(hwnd, _):
            pid = w.DWORD()
            user.GetWindowThreadProcessId(w.HWND(hwnd), c.byref(pid))
            if pid.value == proc.pid:
                user.EnumChildWindows(w.HWND(hwnd), child, 0)
            return True
        user.EnumWindows(top, 0)
        return found

    def wait(proc, label):
        limit = time.monotonic() + 12
        while time.monotonic() < limit:
            assert proc.poll() is None, proc.returncode
            items = controls(proc)
            if label in items:
                return items[label]
            time.sleep(.1)
        raise AssertionError((proc.args, label, items))

    def close(proc):
        @callback
        def end(hwnd, _):
            pid = w.DWORD()
            user.GetWindowThreadProcessId(w.HWND(hwnd), c.byref(pid))
            if pid.value == proc.pid:
                buf = c.create_unicode_buffer(150)
                user.GetWindowTextW(w.HWND(hwnd), buf, 150)
                if "制作器" in buf.value:
                    user.PostMessageW(w.HWND(hwnd), 16, 0, 0)
            return True
        user.EnumWindows(end, 0)
        proc.wait(timeout=8)

    waiting, connected = "制作器と連携（待機中）", "制作器と連携（接続中）"
    try:
        v = launch(vm, style)
        wait(v, waiting)
        other = launch(pm, second)
        wait(other, waiting)
        wait(v, waiting)
        prosody = launch(pm, style)
        link = wait(prosody, connected)
        wait(v, connected)
        adjust = wait(prosody, "声の音程補正")
        assert user.SendMessageW(w.HWND(adjust), 0xf0, 0, 0) == 1
        user.SendMessageW(w.HWND(link), 0xf5, 0, 0)
        wait(v, waiting)
        wait(prosody, "制作器と連携")
        user.SendMessageW(w.HWND(link), 0xf5, 0, 0)
        wait(v, connected)
        wait(prosody, connected)
        # Read only the maps for our own unique temporary folder.
        def draft(role):
            k = c.windll.kernel32
            stat = style.stat()
            key = f"Local\\NesoraFuru.MakerLink.1.{stat.st_dev}.{stat.st_ino >> 32}.{stat.st_ino & 0xffffffff}.{role}"
            k.OpenFileMappingW.restype = w.HANDLE
            k.MapViewOfFile.restype = c.c_void_p
            mapping = k.OpenFileMappingW(4, 0, key)
            assert mapping, key
            try:
                data = k.MapViewOfFile(w.HANDLE(mapping), 4, 0, 0, 0)
                assert data
                try:
                    length = w.DWORD.from_address(data).value
                    assert 0 < length < 1024**2
                    return json.loads(c.string_at(data+4, length))
                finally:
                    k.UnmapViewOfFile(c.c_void_p(data))
            finally:
                k.CloseHandle(w.HANDLE(mapping))
        assert draft("rules")["adjust"] and draft("voice")["matchVoiceF0"]
        check = wait(v, "有声音の平均音程を基本周波数に合わせる")
        user.SendMessageW(w.HWND(check), 0xf5, 0, 0)
        time.sleep(.35)
        assert not draft("voice")["matchVoiceF0"]
        user.SendMessageW(w.HWND(check), 0xf5, 0, 0)
        base = wait(prosody, "200")
        user.SendMessageW(w.HWND(base), 12, 0, "232")
        time.sleep(.35)
        assert draft("rules")["rules"]["pitch"]["baseHz"] == 232
        assert draft("voice")["matchVoiceF0"]
        user.SendMessageW(w.HWND(base), 12, 0, "200")
        time.sleep(.8)
        assert draft("rules")["rules"]["pitch"]["baseHz"] == 200
        print("PASS unsaved edits sent in both directions")
        close(v)
        wait(prosody, waiting)
        close(prosody)
        close(other)
        print("PASS paired UI, isolated folders, correction, toggle, reconnect and exit")
    finally:
        for proc in processes:
            if proc.poll() is None:
                proc.terminate()
                proc.wait(timeout=5)


with tempfile.TemporaryDirectory() as temp:
    work = Path(temp)
    original = (root / "voices/NesoraYura/voices/default/voice.json").read_bytes()
    style, second = (work / "voices" / x / "voices/default" for x in ("声 A", "声 B"))
    for folder in [style, second]:
        folder.mkdir(parents=True)
        (folder / "voice.json").write_bytes(original)
    check_workers()
    if args.windows:
        check_windows()
    for folder in [style, second]:
        assert (folder / "voice.json").read_bytes() == original
        assert not (folder / "prosody.json").exists()
