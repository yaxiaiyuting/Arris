/* Local-only interactions: no telemetry, account access or automatic media playback. */
(()=>{'use strict';
const tabs=[...document.querySelectorAll('[data-showcase]')];
function choose(tab,focus=false){tabs.forEach(b=>{const active=b===tab;b.setAttribute('aria-selected',String(active));b.tabIndex=active?0:-1;document.getElementById(b.getAttribute('aria-controls')).hidden=!active});if(focus)tab.focus()}
tabs.forEach((b,i)=>{b.addEventListener('click',()=>choose(b));b.addEventListener('keydown',e=>{const keys={ArrowRight:(i+1)%tabs.length,ArrowLeft:(i+tabs.length-1)%tabs.length,Home:0,End:tabs.length-1};if(Object.hasOwn(keys,e.key)){e.preventDefault();choose(tabs[keys[e.key]],true)}})});
const dialog=document.querySelector('.screenshot-dialog'),large=document.getElementById('large-screenshot');
let trigger=null;
document.querySelectorAll('[data-screen]').forEach(b=>b.addEventListener('click',()=>{large.src=b.dataset.screen;large.alt=b.querySelector('img').alt;trigger=b;if(typeof dialog.showModal==='function')dialog.showModal();else window.open(b.dataset.screen,'_blank','noopener,noreferrer')}));
const close=()=>dialog.close();document.getElementById('close-screenshot').addEventListener('click',close);
dialog.addEventListener('click',e=>{if(e.target===dialog){const b=dialog.getBoundingClientRect();if(e.clientX<b.left||e.clientX>b.right||e.clientY<b.top||e.clientY>b.bottom)close()}});
dialog.addEventListener('close',()=>{if(trigger)trigger.focus()});
const select=document.getElementById('android-version'),advice=document.getElementById('version-advice'),link=document.getElementById('recommended-download'),mirrorSelect=document.getElementById('download-mirror');
const downloadSection=document.getElementById('download');
const mirrorLinks=downloadSection?[...downloadSection.querySelectorAll('a[href^="/get/"]')]:[];
mirrorLinks.forEach(a=>{a.dataset.baseHref=a.getAttribute('href')});
const applyMirrorToLink=(a)=>{
  const base=a.dataset.baseHref||a.getAttribute('href')||'';
  if(!base.startsWith('/get/')){a.href=base;return}
  const m=mirrorSelect?mirrorSelect.value:'auto';
  if(!m||m==='auto'){a.href=base;return}
  const u=new URL(base,window.location.origin);
  u.searchParams.set('m',m);
  a.href=u.pathname+u.search+u.hash;
};
const iosSourceCode=document.getElementById('ios-source-url');
const iosSchemeLinks=[...document.querySelectorAll('[data-ios-scheme]')];
const syncIosSource=()=>{
  const m=mirrorSelect?mirrorSelect.value:'auto';
  const base='https://arris.de5.net/ios/source.json';
  const srcUrl=m&&m!=='auto'?`${base}?m=${encodeURIComponent(m)}`:base;
  if(iosSourceCode)iosSourceCode.textContent=srcUrl;
  iosSchemeLinks.forEach(a=>{
    const scheme=a.dataset.iosScheme;
    if(scheme)a.href=`${scheme}://source?url=${encodeURIComponent(srcUrl)}`;
  });
};
const syncAllMirrors=()=>{mirrorLinks.forEach(applyMirrorToLink);syncIosSource()};
if(mirrorSelect)mirrorSelect.addEventListener('change',syncAllMirrors);
document.querySelectorAll('[data-copy-target]').forEach(btn=>{
  const orig=btn.textContent;
  let timer=null;
  btn.addEventListener('click',async()=>{
    const el=document.getElementById(btn.dataset.copyTarget);
    const text=el?el.textContent.trim():'';
    if(!text)return;
    try{
      await navigator.clipboard.writeText(text);
      btn.textContent='已复制';
    }catch{
      btn.textContent='请手动复制';
    }
    clearTimeout(timer);
    timer=setTimeout(()=>{btn.textContent=orig},2000);
  });
});
const probeBtn=document.getElementById('probe-mirrors'),probeStatus=document.getElementById('mirror-probe-status');
const mirrorHosts={kr:'github.chenc.dev',net:'ghproxy.net',glowp:'hub.glowp.xyz',eo:'ghproxy.monkeyray.net',cf:'gh-proxy.org',dpik:'gh.dpik.top'};
const probeTarget='https://raw.githubusercontent.com/yaxiaiyuting/Arris/master/relay/public/dl/manifest.json';
if(probeBtn&&mirrorSelect){
  probeBtn.addEventListener('click',async()=>{
    const opts=[...mirrorSelect.options];
    opts.forEach(o=>{if(!o.dataset.baseLabel)o.dataset.baseLabel=o.textContent});
    probeBtn.disabled=true;
    if(probeStatus)probeStatus.textContent='正在按你当前网络并行测速 6 条线路…';
    const ctl=new AbortController();
    const timer=setTimeout(()=>ctl.abort(),5000);
    try{
      const entries=Object.entries(mirrorHosts);
      const results=await Promise.all(entries.map(async([id,host])=>{
        const started=performance.now();
        try{
          await fetch(`https://${host}/${probeTarget}?_t=${Date.now()}`,{mode:'no-cors',cache:'no-store',signal:ctl.signal});
          return {id,host,ms:performance.now()-started};
        }catch{
          return {id,host,ms:Number.POSITIVE_INFINITY};
        }
      }));
      clearTimeout(timer);
      const byId=Object.fromEntries(results.map(r=>[r.id,r]));
      opts.forEach(o=>{
        const r=byId[o.value];
        if(!r)return;
        o.textContent=Number.isFinite(r.ms)?`${o.dataset.baseLabel} · ${Math.round(r.ms)} ms`:`${o.dataset.baseLabel} · 超时/不可达`;
      });
      const valid=results.filter(r=>Number.isFinite(r.ms)).sort((a,b)=>a.ms-b.ms);
      const best=valid[0];
      if(best){
        mirrorSelect.value=best.id;
        syncAllMirrors();
        const selectedOpt=opts.find(o=>o.value===best.id);
        const bestLabel=selectedOpt?selectedOpt.dataset.baseLabel:best.host;
        if(probeStatus)probeStatus.textContent=`已自动切至最快：${bestLabel}（${Math.round(best.ms)} ms），下方下载按钮已同步更新。`;
      }else if(probeStatus){
        probeStatus.textContent='当前 6 条节点均超时，可尝试 Gitee 国内镜像或本站直链。';
      }
    }finally{
      clearTimeout(timer);
      probeBtn.disabled=false;
    }
  });
}
const versionOptions={
  modern:{advice:'推荐主线，获得新功能与持续修复。',text:'下载主线 APK ↗',href:'/get/latest.apk'},
  legacy:{advice:'推荐 3.7.x LTS，保留旧设备兼容并持续修复问题。',text:'下载 LTS APK ↗',href:'/get/lts-latest.apk'},
  windows:{advice:'Windows 10 / 11 提供安装版 EXE 与免安装 ZIP，国内自动走加速通道，上方可切换备用线路。',text:'下载 Windows 安装版 ↗',href:'/get/Arris-Setup-x64.exe'},
  win7:{advice:'Windows 7 SP1（x64）独立兼容版，提供安装版 EXE 与免安装 ZIP，国内自动走加速通道，上方可切换备用线路。',text:'下载 Win7 兼容版 ↗',href:'/get/Arris-Legacy-Win7-Setup-x64.exe'},
  'linux-deb':{advice:'提供 Debian / Ubuntu 预编译 .deb 包（sudo apt install ./arris-desktop_1.0.1-1_amd64.deb），国内自动走加速通道，上方可切换备用线路。',text:'下载 Debian / Ubuntu .deb ↗',href:'/get/arris-desktop_1.0.1-1_amd64.deb'},
  'linux-rpm':{advice:'提供 Fedora / RPM 预编译 .rpm 包（sudo dnf install ./arris-desktop-1.0.1-1.x86_64.rpm），国内自动走加速通道，上方可切换备用线路。',text:'下载 Fedora / RPM .rpm ↗',href:'/get/arris-desktop-1.0.1-1.x86_64.rpm'},
  'linux-arch':{advice:'Arch / Manjaro 请使用下方 Linux 卡片中的 PKGBUILD 命令一键构建安装（makepkg -sfi）。',text:'查看 Arch 安装命令 ↓',href:'#linux-install'},
  ios:{advice:'iOS / iPadOS 18+ 实验预览版（ARM64），需通过 LiveContainer + SideStore 或 iloader 个人侧载；下载走国内加速通道，下方提供完整侧载流程与加速应用源。',text:'下载 iOS 测试版 IPA ↗',href:'/get/Arris-1.0.1-iOS-arm64-preview.ipa'},
  'macos-arm64':{advice:'macOS 14.4+ Apple 芯片（M1–M4）实验预览版；解压拖入应用程序后需执行 xattr -cr /Applications/Arris.app 解除隔离属性，下载走国内加速通道。',text:'下载 macOS ARM64 测试版 ↗',href:'/get/Arris-1.0.1-macOS-arm64-preview.zip'},
  'macos-x64':{advice:'macOS 14.4+ Intel / x64 黑苹果实验预览版；解压拖入应用程序后需执行 xattr -cr /Applications/Arris.app 解除隔离属性，下载走国内加速通道。',text:'下载 macOS Intel 测试版 ↗',href:'/get/Arris-1.0.1-macOS-x86_64-preview.zip'},
  older:{advice:'当前版本最低支持 Android 7，暂不提供适配此系统的安装包。',hidden:true},
};
select.addEventListener('change',()=>{const opt=versionOptions[select.value]||versionOptions.modern;advice.textContent=opt.advice;if(opt.hidden){link.hidden=true;return}link.hidden=false;link.textContent=opt.text;link.dataset.baseHref=opt.href;if(opt.href.startsWith('/get/'))applyMirrorToLink(link);else link.href=opt.href});
})();

/* 4.0.0 · 章节入场：只观察 [data-reveal]，一次触发后即解绑；
   尊重 prefers-reduced-motion（此时直接全部可见）。 */
(()=>{
  const targets=[...document.querySelectorAll('[data-reveal]')];
  if(!targets.length)return;
  if(window.matchMedia('(prefers-reduced-motion: reduce)').matches||!('IntersectionObserver' in window)){
    targets.forEach(el=>el.classList.add('is-in'));
    return;
  }
  const io=new IntersectionObserver((entries)=>{
    entries.forEach(e=>{
      if(!e.isIntersecting)return;
      e.target.classList.add('is-in');
      io.unobserve(e.target);
    });
  },{rootMargin:'0px 0px -12% 0px',threshold:.12});
  targets.forEach(el=>io.observe(el));
})();


/* 下载镜像测速（4.0.10）。
 *
 * 官网直链走 Cloudflare，国内线路差别很大；Gitee / gh-proxy 往往更快。
 * 这里对每条镜像各发一个 256 KB 的 Range 请求（不下载整包），按**字节/毫秒**排序，
 * 把最快的那条标成「推荐」。任何一条失败都只是不参与比较，不影响其它条。
 *
 * 为什么用 fetch + AbortController：浏览器里没有更轻的探测手段；
 * no-cors 拿不到 body，但 res.arrayBuffer() 在 no-cors 下不可读，所以直接按
 * 响应时间 + 传输完成时间做粗排（对"哪条更快"足够，不做精确带宽测量）。
 */
(() => {
  const buttons = document.querySelectorAll('.mirror-probe');
  if (!buttons.length) return;

  const timeOne = async (url, signal) => {
    const started = performance.now();
    const res = await fetch(url, { mode: 'no-cors', signal, cache: 'no-store' });
    // no-cors 下 res.ok 恒为 false、body 不可读；能走到这里说明至少握手 + 首个字节回来了。
    void res;
    return performance.now() - started;
  };

  buttons.forEach((btn) => {
    btn.addEventListener('click', async () => {
      const row = btn.closest('[data-mirror-root]');
      const status = row && row.querySelector('.mirror-status');
      const links = row ? [...row.querySelectorAll('.mirror-link')] : [];
      const urls = (btn.dataset.probe || '').split('|').filter(Boolean);
      if (!urls.length) return;
      btn.disabled = true;
      if (status) status.textContent = '正在测速…';
      const ctl = new AbortController();
      const timer = setTimeout(() => ctl.abort(), 6000);
      try {
        const results = await Promise.all(
          urls.map(async (url) => {
            try {
              return { url, ms: await timeOne(url, ctl.signal) };
            } catch {
              return { url, ms: Number.POSITIVE_INFINITY };
            }
          }),
        );
        clearTimeout(timer);
        results.sort((a, b) => a.ms - b.ms);
        const best = results.find((r) => Number.isFinite(r.ms));
        links.forEach((a) => {
          a.removeAttribute('data-best');
          if (best && a.href === best.url) a.dataset.best = '1';
        });
        if (status) {
          status.textContent = best
            ? `最快：${new URL(best.url).host}（${Math.round(best.ms)}ms 首包）`
            : '三条都没连通，试试应用内更新';
        }
      } finally {
        clearTimeout(timer);
        btn.disabled = false;
      }
    });
  });
})();
