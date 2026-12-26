#!/usr/bin/env python3
"""Inject a consistent nav bar into every Intro HTML file (after <body>).
Content is never touched — only the nav bar is added."""

import os, re

DIR = os.path.dirname(os.path.abspath(__file__))

# Reading order — determines prev/next links
ORDER = [
    ("tcp.html",           "TCP Connection"),
    ("http.html",          "HTTP/1.1 Protocol"),
    ("https.html",         "HTTPS & TLS"),
    ("filesystem.html",    "Linux Filesystem"),
    ("overview.html",      "Server Overview"),
    ("lifecycle.html",     "Server Lifecycle"),
    ("nginx-process.html", "Nginx Request Flow"),
    ("nginx-structs.html", "Nginx Config Hierarchy"),
    ("phase1-sockets.html","Phase 1: Sockets"),
    ("phase2-handling.html","Phase 2: GET/POST/DELETE"),
    ("project-flow.html",  "Full Project Flow"),
    ("structs.html",       "C++ Data Structures"),
    ("config.html",        "Config File Explorer"),
    ("simulator.html",     "HTTP Simulator"),
]

NAV_CSS = """<style id="__nav_css__">
.__nav {
  position:fixed; top:0; left:0; right:0; z-index:9999;
  background:rgba(14,15,17,0.92); backdrop-filter:blur(12px);
  border-bottom:1px solid #2a2d33;
  display:flex; align-items:center; gap:0;
  height:44px; padding:0 16px; font-family:'JetBrains Mono',monospace;
}
.__nav-home {
  display:flex; align-items:center; gap:8px;
  color:#0d9e75; font-size:11px; font-weight:600;
  text-decoration:none; padding:0 12px 0 0;
  border-right:1px solid #2a2d33; margin-right:12px; height:44px;
  transition:color 0.15s;
}
.__nav-home:hover { color:#4caf76; }
.__nav-title { color:#9aa0ab; font-size:11px; flex:1; white-space:nowrap; overflow:hidden; text-overflow:ellipsis; }
.__nav-progress { display:flex; align-items:center; gap:8px; margin:0 14px; }
.__nav-pb-track { width:80px; height:4px; background:#1e2024; border-radius:2px; }
.__nav-pb-fill { height:100%; border-radius:2px; background:linear-gradient(90deg,#0d9e75,#4a9eed); transition:width 0.4s; }
.__nav-pb-txt { color:#5c6370; font-size:10px; white-space:nowrap; }
.__nav-mark {
  background:none; border:1px solid #2a2d33; border-radius:5px;
  color:#5c6370; font-size:10px; font-family:'JetBrains Mono',monospace;
  padding:3px 9px; cursor:pointer; transition:all 0.15s; margin-right:10px;
}
.__nav-mark:hover { border-color:#0d9e75; color:#0d9e75; }
.__nav-mark.done { border-color:#0d9e75; color:#0d9e75; background:#0a2e23; }
.__nav-mark.done::before { content:'✓ '; }
.__nav-btn {
  display:flex; align-items:center; gap:5px;
  color:#5c6370; font-size:10px; text-decoration:none;
  padding:4px 10px; border-radius:5px; border:1px solid #2a2d33;
  transition:all 0.15s; white-space:nowrap;
}
.__nav-btn:hover { color:#e8eaed; border-color:#363a42; }
.__nav-btn + .__nav-btn { margin-left:6px; }
.__nav-sep { color:#2a2d33; font-size:14px; margin:0 2px; }
.__body-pad { padding-top:44px !important; }
</style>"""

NAV_SCRIPT = """<script id="__nav_js__">
(function(){
  var KEY='webserv_visited';
  var FILE=location.pathname.split('/').pop();
  function getV(){try{return JSON.parse(localStorage.getItem(KEY)||'{}')}catch(e){return {}}}
  function setV(v){localStorage.setItem(KEY,JSON.stringify(v))}
  function updateProgress(){
    var v=getV(); var n=Object.keys(v).length; var tot=14;
    var fill=document.getElementById('__pb_fill__');
    var txt=document.getElementById('__pb_txt__');
    if(fill) fill.style.width=Math.round(n/tot*100)+'%';
    if(txt)  txt.textContent=n+'/'+tot;
  }
  function updateMark(){
    var v=getV(); var btn=document.getElementById('__mark_btn__');
    if(!btn) return;
    if(v[FILE]){ btn.classList.add('done'); btn.textContent='Read'; }
    else { btn.classList.remove('done'); btn.textContent='Mark read'; }
  }
  window.__toggleMark=function(){
    var v=getV();
    if(v[FILE]) delete v[FILE]; else v[FILE]=true;
    setV(v); updateMark(); updateProgress();
  };
  document.addEventListener('DOMContentLoaded',function(){
    updateProgress(); updateMark();
    // auto-mark on scroll to bottom
    window.addEventListener('scroll',function(){
      if((window.innerHeight+window.scrollY)>=document.body.scrollHeight-100){
        var v=getV(); if(!v[FILE]){ v[FILE]=true; setV(v); updateMark(); updateProgress(); }
      }
    });
  });
})();
</script>"""

def make_nav(filename, title, prev_item, next_item):
    prev_html = ''
    if prev_item:
        prev_html = f'<a class="__nav-btn" href="{prev_item[0]}">← {prev_item[1]}</a>'
    next_html = ''
    if next_item:
        next_html = f'<a class="__nav-btn" href="{next_item[0]}">{next_item[1]} →</a>'
    sep = '<span class="__nav-sep">|</span>' if prev_item and next_item else ''

    return f"""<nav class="__nav">
  <a class="__nav-home" href="index.html">⌂ Hub</a>
  <span class="__nav-title">{title}</span>
  <div class="__nav-progress">
    <div class="__nav-pb-track"><div class="__nav-pb-fill" id="__pb_fill__" style="width:0%"></div></div>
    <span class="__nav-pb-txt" id="__pb_txt__">0/14</span>
  </div>
  <button class="__nav-mark" id="__mark_btn__" onclick="__toggleMark()">Mark read</button>
  {prev_html}{sep}{next_html}
</nav>"""

processed = 0
for i, (fname, title) in enumerate(ORDER):
    fpath = os.path.join(DIR, fname)
    if not os.path.exists(fpath):
        print(f"  SKIP (not found): {fname}")
        continue

    with open(fpath, 'r', encoding='utf-8') as f:
        html = f.read()

    # Skip if already injected
    if '__nav_css__' in html:
        print(f"  SKIP (already done): {fname}")
        continue

    prev_item = ORDER[i-1] if i > 0 else None
    next_item = ORDER[i+1] if i < len(ORDER)-1 else None
    nav_html = make_nav(fname, title, prev_item, next_item)

    # Inject CSS before </head>
    html = html.replace('</head>', NAV_CSS + '\n</head>', 1)
    # Inject nav bar right after <body> (with optional attrs)
    html = re.sub(r'(<body[^>]*>)', r'\1\n' + nav_html.replace('\\', '\\\\'), html, count=1)
    # Add padding to body
    html = re.sub(r'(<body[^>]*>)', lambda m: m.group(0).replace('>', ' class="__body_pad__">', 1) if 'class=' not in m.group(0) else m.group(0), html, count=1)
    # Inject script before </body>
    html = html.replace('</body>', NAV_SCRIPT + '\n</body>', 1)

    with open(fpath, 'w', encoding='utf-8') as f:
        f.write(html)
    print(f"  ✓ {fname}")
    processed += 1

print(f"\nDone — {processed} files updated.")
