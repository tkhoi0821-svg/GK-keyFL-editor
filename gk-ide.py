#!/usr/bin/env python3
"""GK IDE - trinh soan thao chay tren trinh duyet cho kho GK KeyFL Editor.
Chay:  python3 gk-ide.py        (tu mo trinh duyet, chi nghe tren 127.0.0.1, co ma phien ngau nhien)
Chi doc/ghi duoc file BEN TRONG thu muc chua gk-ide.py."""
import http.server, json, os, secrets, subprocess, sys, threading, urllib.parse, webbrowser

ROOT = os.path.dirname(os.path.realpath(__file__))
TOKEN = secrets.token_urlsafe(12)
SKIP = {".git", "__pycache__", "artifacts", "node_modules"}
MAXSIZE = 2 * 1024 * 1024


def safe(rel):
    p = os.path.realpath(os.path.join(ROOT, rel))
    if p != ROOT and not p.startswith(ROOT + os.sep):
        raise ValueError("outside project")
    return p


def run(cmd, timeout=900):
    try:
        r = subprocess.run(cmd, cwd=ROOT, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=timeout)
        return {"code": r.returncode, "out": r.stdout}
    except Exception as e:  # noqa
        return {"code": -1, "out": str(e)}


class H(http.server.BaseHTTPRequestHandler):
    def log_message(self, *a):
        pass

    def send(self, code, body, ctype="application/json"):
        data = body if isinstance(body, bytes) else body.encode("utf-8")
        self.send_response(code)
        self.send_header("Content-Type", ctype + "; charset=utf-8")
        self.send_header("Content-Length", str(len(data)))
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        self.wfile.write(data)

    def authed(self, q):
        return secrets.compare_digest(self.headers.get("X-Token", "") or q.get("t", [""])[0], TOKEN)

    def do_GET(self):
        u = urllib.parse.urlparse(self.path)
        q = urllib.parse.parse_qs(u.query)
        if not self.authed(q):
            return self.send(403, "forbidden", "text/plain")
        if u.path == "/":
            return self.send(200, PAGE, "text/html")
        try:
            if u.path == "/api/tree":
                out = []
                for d, dirs, files in os.walk(ROOT):
                    dirs[:] = sorted(x for x in dirs if x not in SKIP)
                    for f in sorted(files):
                        p = os.path.join(d, f)
                        if os.path.islink(p) or os.path.getsize(p) > MAXSIZE:
                            continue
                        out.append(os.path.relpath(p, ROOT))
                return self.send(200, json.dumps(out))
            if u.path == "/api/file":
                p = safe(q["p"][0])
                raw = open(p, "rb").read()
                if b"\0" in raw:
                    return self.send(415, json.dumps({"error": "binary file"}))
                return self.send(200, json.dumps({"text": raw.decode("utf-8", "replace")}))
        except Exception as e:  # noqa
            return self.send(400, json.dumps({"error": str(e)}))
        self.send(404, "not found", "text/plain")

    def do_POST(self):
        u = urllib.parse.urlparse(self.path)
        if not self.authed(urllib.parse.parse_qs(u.query)):
            return self.send(403, "forbidden", "text/plain")
        n = int(self.headers.get("Content-Length", "0") or 0)
        if n > MAXSIZE * 2:
            return self.send(413, "{}")
        body = json.loads(self.rfile.read(n) or b"{}")
        try:
            if u.path == "/api/save":
                p = safe(body["p"])
                os.makedirs(os.path.dirname(p), exist_ok=True)
                with open(p, "w", encoding="utf-8", newline="\n") as f:
                    f.write(body["text"])
                return self.send(200, json.dumps({"ok": True}))
            if u.path == "/api/build":
                return self.send(200, json.dumps(run(["bash", "build-fedora.sh", "--build-only"])))
            if u.path == "/api/build-plugins":
                return self.send(200, json.dumps(run(["bash", "build-plugins.sh"])))
            if u.path == "/api/run":
                exe = os.path.join(ROOT, "gk-keyfl-editor")
                if not os.path.exists(exe):
                    return self.send(200, json.dumps({"code": 1, "out": "Chua build. Bam Build truoc."}))
                subprocess.Popen([exe], cwd=ROOT, stdin=subprocess.DEVNULL, start_new_session=True)
                return self.send(200, json.dumps({"code": 0, "out": "Da mo editor."}))
            if u.path == "/api/quit":
                self.send(200, json.dumps({"ok": True}))
                threading.Thread(target=self.server.shutdown, daemon=True).start()
                return
        except Exception as e:  # noqa
            return self.send(400, json.dumps({"error": str(e)}))
        self.send(404, "{}")


PAGE = r"""<!doctype html><html lang="vi"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>GK IDE</title><style>
:root{--bg:#0e1015;--pn:#161a21;--hd:#1e232d;--ln:#2b313d;--tx:#e6e9ef;--dim:#8a93a6;--ac:#00c4cc;--ac2:#6a35ff}
@media(prefers-color-scheme:light){:root:not([data-x]){--bg:#0e1015}}
*{box-sizing:border-box}html,body{margin:0;height:100%;background:var(--bg);color:var(--tx);font:13px/1.4 system-ui,"Segoe UI",sans-serif}
#app{display:grid;grid-template-rows:38px 1fr 170px;grid-template-columns:230px 1fr;height:100%}
#top{grid-column:1/3;display:flex;align-items:center;gap:6px;padding:0 10px;background:#0b0d11;border-bottom:1px solid var(--ln)}
#top b{color:var(--ac);margin-right:10px}button{background:#262c37;color:var(--tx);border:0;border-radius:5px;padding:6px 11px;font:inherit;cursor:pointer}
button:hover{background:#333b4a}button.pr{background:#00868c}#top .sp{flex:1}
#side{background:var(--pn);border-right:1px solid var(--ln);overflow:auto;padding:6px 0}
#side div{padding:3px 12px;cursor:pointer;white-space:nowrap;overflow:hidden;text-overflow:ellipsis;color:var(--dim)}
#side div:hover{background:var(--hd)}#side div.on{background:#00868c33;color:var(--tx);box-shadow:inset 2px 0 var(--ac)}
#main{display:flex;flex-direction:column;min-width:0;min-height:0}#tabs{display:flex;background:#10131a;overflow:auto;flex:none}
.tab{padding:7px 12px;color:var(--dim);cursor:pointer;white-space:nowrap;border-right:1px solid var(--ln)}
.tab.on{background:var(--pn);color:var(--tx);box-shadow:inset 0 2px var(--ac)}.tab i{font-style:normal;margin-left:8px;opacity:.6}.tab i:hover{opacity:1}
#ed{position:relative;flex:1;min-height:0;background:var(--pn)}
#gut,#hl,#ta{position:absolute;top:0;bottom:0;margin:0;font:13px/20px ui-monospace,"JetBrains Mono","DejaVu Sans Mono",Consolas,monospace;tab-size:4}
#gut{left:0;width:52px;padding:8px 8px 8px 0;text-align:right;color:#4d5568;overflow:hidden;white-space:pre;background:#12151b;user-select:none}
#hl,#ta{left:52px;right:0;padding:8px 12px;white-space:pre;overflow:auto;border:0;outline:0;resize:none}
#hl{pointer-events:none;color:var(--tx);overflow:hidden}#ta{background:transparent;color:transparent;caret-color:#fff}
#ta::selection{background:#00c4cc55;color:transparent}
.k{color:#c586c0}.t{color:#4ec9b0}.s{color:#ce9178}.c{color:#6a9955}.n{color:#b5cea8}.p{color:#9cdcfe}
#con{grid-column:1/3;background:#0b0d11;border-top:1px solid var(--ln);display:flex;flex-direction:column;min-height:0}
#con h4{margin:0;padding:5px 12px;background:var(--hd);font-weight:600;color:var(--dim)}
#out{flex:1;margin:0;padding:8px 12px;overflow:auto;font:12px/1.5 ui-monospace,"DejaVu Sans Mono",monospace;white-space:pre-wrap}
#st{margin-left:auto;color:var(--dim)}
</style></head><body><div id="app">
<div id="top"><b>GK IDE</b><button id="bSave" class="pr">Save</button><button id="bNew">New file</button><button id="bBuild">Build</button><button id="bPlg">Build plugins</button><button id="bRun">Run editor</button><button id="bRef">Refresh</button><span class="sp"></span><span id="st"></span><button id="bQuit">Quit</button></div>
<div id="side"></div>
<div id="main"><div id="tabs"></div><div id="ed"><div id="gut"></div><pre id="hl"></pre><textarea id="ta" spellcheck="false" autocapitalize="off" autocomplete="off"></textarea></div></div>
<div id="con"><h4>Output</h4><pre id="out">San sang.</pre></div></div>
<script>
const T=new URLSearchParams(location.search).get("t"),$=i=>document.getElementById(i);
const api=async(u,b)=>{const r=await fetch(u,{method:b?"POST":"GET",headers:{"X-Token":T,"Content-Type":"application/json"},body:b?JSON.stringify(b):undefined});return r.json()};
let files=[],tabs=[],cur=null;
const KW=new Set("auto break case char const continue default do double else enum extern float for goto if inline int long register return short signed sizeof static struct switch typedef union unsigned void volatile while".split(" "));
const TY=new Set("NULL uint8_t uint16_t uint32_t uint64_t int32_t size_t u8 u32 FILE bool true false".split(" "));
const esc=s=>s.replace(/&/g,"&amp;").replace(/</g,"&lt;").replace(/>/g,"&gt;");
function lang(p){const e=(p.split(".").pop()||"").toLowerCase();return ["c","h","cpp","hpp","js","ts"].includes(e)?"c":["sh","py","desktop","mk","txt"].includes(e)||/Makefile$/.test(p)?"hash":"plain"}
function hl(t,l){if(l==="plain")return esc(t);
 const re=l==="c"?/(\/\*[\s\S]*?(?:\*\/|$)|\/\/[^\n]*)|("(?:\\.|[^"\\\n])*"?|'(?:\\.|[^'\\\n])*'?)|(^[ \t]*#[ \t]*\w+)|(\b0x[0-9a-fA-F]+\b|\b\d+(?:\.\d+)?f?\b)|(\b[A-Za-z_]\w*\b)/gm:/(#[^\n]*)|("(?:\\.|[^"\\\n])*"?|'(?:\\.|[^'\\\n])*'?)|()()(\b[A-Za-z_]\w*\b)/gm;
 let o="",i=0,m;while((m=re.exec(t))){o+=esc(t.slice(i,m.index));i=re.lastIndex;const x=esc(m[0]);
  if(m[1])o+=`<span class=c>${x}</span>`;else if(m[2])o+=`<span class=s>${x}</span>`;else if(m[3])o+=`<span class=p>${x}</span>`;else if(m[4])o+=`<span class=n>${x}</span>`;
  else o+=KW.has(m[5])&&l==="c"?`<span class=k>${x}</span>`:TY.has(m[5])&&l==="c"?`<span class=t>${x}</span>`:x}
 return o+esc(t.slice(i))}
function paint(){const t=$("ta").value,l=cur?lang(cur.p):"plain";$("hl").innerHTML=hl(t,l)+"\n ";
 const n=t.split("\n").length;let g="";for(let i=1;i<=n;i++)g+=i+"\n";$("gut").textContent=g;sync()}
function sync(){const a=$("ta");$("hl").scrollTop=a.scrollTop;$("hl").scrollLeft=a.scrollLeft;$("gut").scrollTop=a.scrollTop}
function pos(){const a=$("ta"),s=a.value.slice(0,a.selectionStart).split("\n");$("st").textContent=cur?`${cur.p}  Ln ${s.length}, Col ${s[s.length-1].length+1}${cur.dirty?"  *":""}`:""}
function renderTabs(){$("tabs").innerHTML="";tabs.forEach(t=>{const d=document.createElement("div");d.className="tab"+(t===cur?" on":"");d.textContent=t.p.split("/").pop()+(t.dirty?" *":"");
 const x=document.createElement("i");x.textContent="x";x.onclick=e=>{e.stopPropagation();close(t)};d.appendChild(x);d.onclick=()=>show(t);$("tabs").appendChild(d)});
 [...$("side").children].forEach(c=>c.classList.toggle("on",cur&&c.dataset.p===cur.p))}
function show(t){if(cur)cur.text=$("ta").value;cur=t;$("ta").disabled=!t;$("ta").value=t?t.text:"";paint();renderTabs();pos()}
function close(t){if(t.dirty&&!confirm("Bo thay doi chua luu?"))return;const i=tabs.indexOf(t);tabs.splice(i,1);show(cur===t?(tabs[i]||tabs[i-1]||null):cur)}
async function openF(p){let t=tabs.find(x=>x.p===p);if(!t){const r=await api("/api/file?p="+encodeURIComponent(p));if(r.error){$("out").textContent=p+": "+r.error;return}t={p,text:r.text,dirty:false};tabs.push(t)}show(t)}
async function tree(){files=await api("/api/tree");$("side").innerHTML="";files.forEach(p=>{const d=document.createElement("div");d.textContent=p;d.title=p;d.dataset.p=p;d.onclick=()=>openF(p);$("side").appendChild(d)});renderTabs()}
async function save(){if(!cur)return;cur.text=$("ta").value;const r=await api("/api/save",{p:cur.p,text:cur.text});if(r.ok){cur.dirty=false;renderTabs();pos();$("out").textContent="Da luu "+cur.p}else $("out").textContent="Loi luu: "+(r.error||"")}
async function job(u,msg){$("out").textContent=msg;const r=await api(u,{});$("out").textContent=(r.out||r.error||"")+(r.code!==undefined?`\n[ma thoat ${r.code}]`:"");$("out").scrollTop=1e9}
const ta=$("ta");
ta.addEventListener("input",()=>{if(cur){cur.dirty=true;renderTabs()}paint();pos()});ta.addEventListener("scroll",sync);ta.addEventListener("keyup",pos);ta.addEventListener("click",pos);
ta.addEventListener("keydown",e=>{if((e.ctrlKey||e.metaKey)&&e.key==="s"){e.preventDefault();save()}else if(e.key==="Tab"){e.preventDefault();document.execCommand("insertText",false,"    ")}});
$("bSave").onclick=save;$("bRef").onclick=tree;$("bBuild").onclick=async()=>{await save();job("/api/build","Dang build... (lan dau co the lau)")};$("bRun").onclick=()=>job("/api/run","");$("bPlg").onclick=async()=>{await save();job("/api/build-plugins","Dang build plugin...")};
$("bNew").onclick=async()=>{const p=prompt("Ten file moi (vd: plugins/hello.c):");if(!p)return;const r=await api("/api/save",{p,text:""});if(r.ok){await tree();openF(p)}else alert(r.error||"loi")};
$("bQuit").onclick=async()=>{if(tabs.some(t=>t.dirty)&&!confirm("Con file chua luu. Thoat that?"))return;await api("/api/quit",{});document.body.innerHTML="<p style='padding:30px'>Da tat GK IDE. Co the dong tab nay.</p>"};
addEventListener("beforeunload",e=>{if(tabs.some(t=>t.dirty)){e.preventDefault();e.returnValue=""}});
tree().then(()=>files.includes("gk_editor.c")&&openF("gk_editor.c"));
</script></body></html>"""

if __name__ == "__main__":
    srv = http.server.ThreadingHTTPServer(("127.0.0.1", 0), H)
    url = "http://127.0.0.1:%d/?t=%s" % (srv.server_address[1], TOKEN)
    print("GK IDE dang chay tai:\n  " + url + "\nThu muc: " + ROOT + "\nNhan Ctrl+C (hoac nut Quit) de tat.")
    threading.Timer(0.6, lambda: webbrowser.open(url)).start()
    try:
        srv.serve_forever()
    except KeyboardInterrupt:
        pass
