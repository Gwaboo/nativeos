'use strict';
const $ = (sel, parent = document) => parent.querySelector(sel);
const all = (sel, parent = document) => [...parent.querySelectorAll(sel)];
const fmt = n => n.toLocaleString('en-US', { maximumFractionDigits: 4 });
const col = (rows, i) => rows.map(r => r[i]);
const sum = vals => vals.reduce((a, b) => a + b, 0);
function median(vals) {
  const a = [...vals].sort((a,b) => a-b);
  return (a[Math.floor(a.length/2)] + a[Math.floor((a.length-1)/2)]) / 2;
}
const colors = ['var(--accent)', 'var(--secondary)', 'var(--orange)'];
const tabs = all('[role=tab]');
const panel = $('#panel');
const state = { tab:'timing', mode:'filter', unit:'ns', cpu:'filter', memory:'read', size:'32' };
let graph;
function choose(list, value, prop = 'aria-pressed') {
  for (const el of list) el.setAttribute(prop, String(el === value));
}
function controls(label, key, options) {
  return `<div class="segmented" role="group" aria-label="${label}">${options.map(([id, title]) =>
    `<button data-key="${key}" data-value="${id}" aria-pressed="${id === state[key]}">${title}</button>`).join('')}</div>`;
}
function heading(title, description, switches) {
  return `<div class="panelhead"><div><h3>${title}</h3><p class="description">${description}</p></div><div class="options">${switches}</div></div>`;
}
function stats(values, kind = 'stats') {
  return `<div class="${kind}">${values.map(([label, value, unit]) =>
    `<div><span class="minor">${label}</span><strong>${value}${unit ? ` <em>${unit}</em>` : ''}</strong></div>`).join('')}</div>`;
}
function fine(text) { return `<p class="fine">${text}</p>`; }
function table(title, headers, rows) {
  return `<div class="tablewrap"><table><caption>${title}</caption><thead><tr>${headers.map(h=>`<th scope="col">${h}</th>`).join('')}</tr></thead><tbody>${rows.map(([label,...rest]) =>
    `<tr><th scope="row">${label}</th>${rest.map(item=>`<td>${item}</td>`).join('')}</tr>`).join('')}</tbody></table></div>`;
}
function chart(config) {
  graph = config;
  const {title, series, foot, description} = config;
  return `<div class="chartarea">
    <div class="graphhead"><span class="graphTitle">${title}</span><div class="legend">${series.map(([name],i)=>`<span style="--color:${colors[i]}">${name}</span>`).join('')}</div></div>
    <div class="plot" role="slider" tabindex="0" aria-label="${description}" aria-valuemin="1" aria-valuemax="${series[0][1].length}" aria-valuenow="1"><svg aria-hidden="true"></svg><div class="tooltip" aria-hidden="true"></div></div>
    <div class="plotfoot"><span>${foot}</span><span>Tap or use ← → to inspect</span></div>
  </div>`;
}
function drawPlot() {
  const plot = $('.plot');
  if (!plot || !graph) return;
  const {series, xLabel, point, unit, ticks, digits=0, log=false} = graph;
  const svg = $('svg',plot), tooltip = $('.tooltip',plot);
  const width = svg.clientWidth, height = svg.clientHeight;
  const n = series[0][1].length, small = width < 520;
  const left = log ? 48 : digits===5 ? 45 : 33, right = width - (graph.margin || 18);
  const top = 12, bottom = height - 32;
  const scale = v => log ? Math.log10(v) : v;
  const x = i => left + (right-left)*i/(n-1);
  const y = v => bottom - (bottom-top)*(scale(v)-scale(ticks[0]))/(scale(ticks.at(-1))-scale(ticks[0]));
  const xy = (v,i) => x(i).toFixed(2) + ',' + y(v).toFixed(2);
  const axis = (xx,yy,text,anchor='middle')=>`<text x="${xx}" y="${yy}" class="axis" text-anchor="${anchor}">${text}</text>`;
  let lines = `<defs><linearGradient id="shade" x1="0" y1="0" x2="0" y2="1"><stop stop-color="#62bcff" stop-opacity=".21"/><stop offset="1" stop-color="#62bcff" stop-opacity="0"/></linearGradient></defs>`;
  for (const tick of ticks) lines += `<path d="M${left} ${y(tick)}H${right}" stroke="#23344b" stroke-dasharray="3 4"/>` + axis(left-10,y(tick)+4,fmt(tick),'end');
  const marks = Math.min(small ? 5 : 10,n);
  for(let j=0;j<marks;j++){
    const i = Math.round(j*(n-1)/(marks-1));
    lines += axis(x(i),bottom+23,xLabel ? xLabel(i) : fmt(i+1));
  }
  for (let k=series.length-1;k>=0;k--){
    const vals=series[k][1], color=colors[k], path='M'+vals.map(xy).join(' L');
    if(k===0)lines+=`<path d="${path} L${right} ${bottom}H${left}Z" fill="url(#shade)"/>`;
    lines+=`<path d="${path}" stroke="${color}" stroke-width="${n>500 ? 1.15 : 2.1}" fill="none"/>`;
    if (n<=16) lines += vals.map((v,i)=>`<circle cx="${x(i)}" cy="${y(v)}" r="3.6" fill="${color}"/>`).join('');
  }
  svg.innerHTML=lines+`<g visibility="hidden"><path stroke="#a6a9a9" stroke-dasharray="4 3" d="M0 ${top}V${bottom}"/>${series.map((_,i)=>`<circle r="4" fill="${colors[i]}" stroke="#0a121e" stroke-width="1.5"/>`).join('')}</g>`;
  const cursor=$('g',svg);
  const dots=all('circle',cursor);
  let idx=0;
  function inspect(i, show=true) {
    idx=Math.max(0,Math.min(i,n-1));
    const values=series.map(([name,a])=>name+'   '+a[idx].toFixed(digits)+' '+unit);
    const msg=[point(idx),...values].join('\n');
    plot.setAttribute('aria-valuenow',idx+1);
    plot.setAttribute('aria-valuetext',msg);
    if(!show)return;
    cursor.setAttribute('visibility','visible');
    cursor.setAttribute('transform','translate('+x(idx)+' 0)');
    dots.forEach((dot,k)=>dot.setAttribute('cy',y(series[k][1][idx])));
    tooltip.textContent=msg;
    tooltip.style.display='block';
    const tw=tooltip.offsetWidth;
    const proposed = x(idx)+tw+13>width ? x(idx)-tw-13 : x(idx)+13;
    tooltip.style.left=Math.min(width-tw,Math.max(0,proposed))+'px';
  }
  function hide(){cursor.setAttribute('visibility','hidden'); tooltip.style.display='none';}
  inspect(0,false);
  plot.onpointermove=plot.onpointerdown=e=>inspect(Math.round((e.clientX-plot.getBoundingClientRect().left-left)*(n-1)/(right-left)));
  plot.onpointerleave=e=>{if(e.pointerType==='mouse')hide();};
  plot.onblur=hide;
  plot.onfocus=()=>inspect(idx);
  plot.onkeydown=e=>{
    const keys={Home:0,End:n-1,ArrowLeft:idx-1,ArrowRight:idx+1,ArrowDown:idx-1,ArrowUp:idx+1,PageDown:idx-10,PageUp:idx+10};
    if(e.key==='Escape')hide();
    if(Object.hasOwn(keys,e.key)){e.preventDefault();inspect(keys[e.key]);}
  };
}
function timing(){
  const idle=state.mode==='idle', data=D[state.mode];
  const ticks=state.unit==='ticks', cycles=state.unit==='cycles';
  const factor=cycles?median(col(D.rates,4))/1000:1;
  const convert=vals=>vals.map(v=>Math.round(v*factor*10)/10);
  const max=v=>Math.max(...v);
  const vals=ticks?[col(data,4)]:[3,2,1].map(i=>convert(col(data,i)));
  const u=ticks?'ticks':cycles?'cycles':'ns';
  const units=[['ns','ns'],['ticks','TSC ticks']];
  if(!idle)units.push(['cycles','Est. cycles']);
  const switches = controls('Worker activity','mode',[['filter','Under load'],['idle','Idle']])+controls('Timing unit','unit',units);
  const details = ticks ? [['Median peak',median(vals[0]),u],['Highest peak',max(vals[0]),u],['TSC rate','792.1294','MHz'],['Windows',data.length]] :
    [['Median',median(vals[2]),u],['99th percentile',median(vals[1]),u],['Longest gap',max(vals[0]),u],['Gaps ≥ 1 <span class="unit">µs</span>',sum(col(data,5))]];
  const label = ticks?'Peak TSC ticks':cycles?'Estimated CPU cycles':'Loop interval (ns)';
  const note = ticks ? 'These are the recorded TSC counts for the longest interval in each window. The invariant time stamp counter runs independently of the active CPU clock.' :
    cycles ? 'Estimate only. Each rounded interval in nanoseconds is multiplied by 2.80 cycles/ns, the active clock sampled on core 0 under load. Core frequency varies at idle, so this view is available under load only.' :
    'Each point summarizes 100 ms of consecutive timestamp reads. The median and p99 are medians across windows. These gaps include the loop itself. They do not measure application or interrupt latency.';
  return heading('Core 0 timing',idle?'Worker cores 1–3 idle':'Worker cores 1–3 filtering at full load',switches)+stats(details)+
    chart({title:label,series:vals.map((a,i)=>[['Maximum','P99','Median'][i],a]),unit:u,
      point:i=>'Window '+(i+1),ticks:ticks?[14,16,18,20,22,24]:cycles?[45,55,65,75,85]:[16,18,20,22,24,26,28,30],
      digits:cycles?1:0,foot:'Window number · 100 ms each',description:label+' by sampling window on core 0'})+
    stats([['Intervals measured',fmt(sum(col(data,0)))],['Total sample time','18 seconds'],['Peak TSC count',max(col(data,4))+' ticks'],['SMIs observed',sum(col(data,8))]],'factbar')+fine(note);
}
function bars(title, groups, names, unit) {
  return `<div class="chartarea"><div class="graphhead"><span class="graphTitle">${title}</span></div>${groups.map(([name,sub,vals])=>
    `<div class="group"><div class="groupTitle">${name}<small>${sub}</small></div>${vals.map((v,i)=>
      `<div class="row" style="--color:${colors[i]}"><span class="rowname">${names[i]}</span><div class="bartrack"><div style="width:${v*100/Math.max(...vals)}%"></div></div><b>${v.toFixed(3)} ${unit}</b></div>`).join('')}</div>`).join('')}</div>`;
}
function processor(){
  const switches=controls('CPU measurement','cpu',[['filter','Throughput'],['simd','SIMD'],['counts','Counters']]);
  const agg=col(D.rates,3).map(n=>n/1e9);
  const clock=median(col(D.rates,4));
  if(state.cpu==='counts'){
    const delta=D.counters[10].map((v,i)=>v-D.counters[0][i]);
    return heading('CPU counters','Compute session · preflight to final snapshot',switches)+
      stats([['Invariant TSC','792.1294','MHz'],['Active clock',fmt(clock),'MHz'],['Core 0 sleeps',fmt(delta[6])],['Poll waits',fmt(delta[8])]])+
      table('Interrupts and sleep time',['Counter','Before','After','Change'],[['Core 0 timers',0],['Network IRQs',4],['USB IRQs',5],['Asleep (ms)',7]].map(([n,i])=>[n,fmt(D.counters[0][i]),fmt(D.counters[10][i]),'+'+fmt(delta[i])]))+
      stats([['TSC tick length','1.2624 ns'],['Clock cycle at 2.8 GHz','0.3571 ns'],['21 ns at 2.8 GHz','≈ 59 cycles'],['SMIs in 36 s sampled','0']],'factbar')+
      fine('The 2.80 GHz figure is the active average on core 0 from APERF and MPERF in each of nine 10 ms samples. The cycle figures are estimates. Each timer count in the table represents an interrupt on core 0. The IRQ and sleep deltas include time between benchmarks. SMI counts cover only the 360 timing windows.');
  }
  if(state.cpu==='simd'){
    const ratios=D.simd.map(row=>row[1]/row[2]);
    return heading('Vector instructions','Same five-tap filter · lower time wins',switches)+
      stats([['Fastest path','AVX2'],['Cores tested','4 / 4'],['Block size','1,024','samples'],['Median vs SSE2',median(ratios.slice(1)).toFixed(2)+'×']])+
      bars('Time per block · bars scaled within each core',D.simd.map(([id,...vals])=>['Core '+id,id?'Worker':'Boot core · before boost',[vals[1],vals[0],vals[2]]]),['AVX2','SSE2','FMA'],'ns')+
      fine('All four cores run 64-bit code with SSE2, AVX, AVX2 and FMA enabled. Each bar is the median of five startup batches. The speedup compares AVX2 with SSE2 on the three workers.');
  }
  return heading('Filter throughput','Three parallel workers · five-tap FIR filter',switches)+
    stats([['Median rate',median(agg).toFixed(3),'GSa/s'],['Best run',Math.max(...agg).toFixed(3),'GSa/s'],['Checksums','27 / 27'],['Highest reading',Math.max(...col(D.rates,5)),'°C']])+
    chart({title:'Billion samples per second',series:[['Three workers',agg]],unit:'GSa/s',digits:5,
      point:i=>'Run '+(i+1),ticks:[6.390,6.392,6.394,6.396,6.398,6.400],foot:'Run number · expanded vertical scale',description:'Combined filter throughput by run',margin:16})+
    table('Worker throughput (GSa/s)',['Worker','Minimum','Median','Maximum'],[0,1,2].map(i=>{
      const a=col(D.rates,i).map(v=>v/1e9);
      return ['Core '+(i+1),Math.min(...a).toFixed(5),median(a).toFixed(5),Math.max(...a).toFixed(5)];
    }))+
    fine('Each run lasted about 3.1 seconds. The chart shows the sum of the worker rates for generated 16-bit inputs. All 27 filter outputs matched independently calculated checksums.');
}
function memory(){
  const switches=controls('Memory benchmark','memory',[['read','Reads'],['copy','Copies']]);
  if (state.memory==='copy') {
    return heading('Warm buffer copies','Repeated copies · lower time wins',switches)+
      stats(D.copy.map(([bytes,s,r,v])=>[fmt(bytes)+' bytes',v.toFixed(3),'ns']))+
      bars('Copy time · bars scaled within each size',D.copy.map(([bytes,scalar,sse2,native])=>[fmt(bytes)+' bytes',bytes<128?'SSE2 selected':'AVX selected',[native,sse2,scalar]]),['Native','SSE2','Scalar'],'ns')+
      fine('Native selects SSE2 for small copies and AVX from 128 bytes. At 64 bytes, selecting the routine adds a small cost compared with calling SSE2 directly. Each value is a median across nine reports.');
  }
  const size=v=>v<1024?v+' KiB':v/1024+' MiB';
  return heading('Memory latency','Dependent reads on core 0 · seven sweeps',switches)+
    stats([0,3,7,11].map(i=>[size(D.read[i][0]),D.read[i][3].toFixed(3),'ns']))+
    chart({title:'Read time (ns)',series:[['Median',col(D.read,3)]],unit:'ns',digits:3,
      point:i=>size(D.read[i][0]),xLabel:i=>size(D.read[i][0]).replace(' KiB','K').replace(' MiB','M'),ticks:[0,10,20,30,40,50,60,70],foot:'Working set · K = KiB, M = MiB',description:'Median read time by working set size'})+
    stats([['L1 data','32 KiB'],['L2 cache','256 KiB'],['Shared L3','6 MiB'],['Cache line','64 bytes']],'factbar')+
    fine('Each read gives the address of the next one. The chain visits cache lines in shuffled order. The steepest step comes as the working set grows from 4 MiB to 8 MiB and outgrows the shared L3 cache.');
}
function ethernet(){
  const [min,mid,p95,p99,max]=D['rtt'+state.size];
  const switches=controls('ICMP payload','size',[['32','32 bytes'],['1472','1,472 bytes']]);
  return heading('Ethernet round trip','ICMP echo · wired LAN · 1 Gbps link',switches)+
    stats([['Median',mid,'µs'],['95th percentile',p95,'µs'],['99th percentile',p99,'µs'],['Longest reply',fmt(max),'µs']])+
    chart({title:'Round trip (<span class="unit">µs</span>) · log scale',series:[[fmt(+state.size)+' bytes',D['echo'+state.size]]],unit:'µs',digits:1,
      point:i=>'Reply '+fmt(i+1),ticks:[100,200,500,1000,2000,5000,10000],log:true,margin:21,foot:'Reply number · warm-ups excluded',description:'Round trip time for each echo reply'})+
    stats([['Fastest reply',min+' µs'],['Replies at this size','2,000 / 2,000'],['Packet loss','0%'],['Bad RX / overruns','0 / 0']],'factbar')+
    fine('A Windows client sent 4,000 measured pings in pairs, switching the order of the two payload sizes each time. All payloads matched. These times include the client, the wired network and Native’s response.');
}
const views = { timing, processor, memory, ethernet };
function render(){
  graph=undefined;
  panel.setAttribute('aria-labelledby',state.tab);
  panel.innerHTML = views[state.tab]();
  drawPlot();
}
panel.addEventListener('click',e=>{
  const el=e.target.closest('[data-key]');
  if(!el)return;
  const {key,value}=el.dataset;
  if(state[key]===value)return;
  state[key]=value;
  if(state.mode==='idle' && state.unit==='cycles')state.unit='ns';
  if(location.hash.startsWith('#benchmarks/'))history.replaceState(null,'',chartURL());
  render();
  $(`[data-key="${key}"][data-value="${value}"]`,panel).focus({preventScroll:true});
});
tabs.forEach((el,i)=>{
  el.onclick=()=>{
    state.tab=el.id;
    if(location.hash.startsWith('#benchmarks/'))history.replaceState(null,'',chartURL());
    choose(tabs,el,'aria-selected');
    tabs.forEach(t=>t.tabIndex=t===el?0:-1);
    render();
  };
  el.onkeydown=e=>{
    const lookup={ArrowLeft:(i+tabs.length-1)%tabs.length,ArrowRight:(i+1)%tabs.length,Home:0,End:tabs.length-1};
    if(!Object.hasOwn(lookup,e.key))return;
    e.preventDefault();
    const next=tabs[lookup[e.key]];
    next.focus();
    next.click();
  };
});
render();
let plotWidth=0;
new ResizeObserver(([entry])=>{
  if(entry.contentRect.width!==plotWidth){plotWidth=entry.contentRect.width;drawPlot();}
}).observe(panel);

function setMenu(open){
  $('#hamburger').setAttribute('aria-expanded',open);
  $('#hamburger use').setAttribute('href',open?'#close':'#menu');
  $('#nav').classList.toggle('open',open);
}
$('#hamburger').onclick=()=>setMenu(!$('#nav').classList.contains('open'));
document.addEventListener('click',ev=>{
  if(!ev.target.closest('#hamburger') && $('#nav').classList.contains('open'))setMenu(false);
});
document.addEventListener('keydown',ev=>{
  if(ev.key==='Escape' && $('#nav').classList.contains('open')){
    setMenu(false);
    $('#hamburger').focus();
  }
});
const menuLinks=all('#nav a');
const sections=menuLinks.map(a=>$(a.hash));
let selectedSection=-1;
function navigation(){
  const atEnd=window.scrollY+window.innerHeight>=document.documentElement.scrollHeight-3;
  const index=atEnd?sections.length-1:Math.max(0,sections.findLastIndex(sec=>sec.getBoundingClientRect().top<=window.innerHeight*.28));
  if(index===selectedSection)return;
  selectedSection=index;
  menuLinks.forEach((el,i)=>i===index?el.setAttribute('aria-current','location'):el.removeAttribute('aria-current'));
}
window.addEventListener('scroll',navigation,{passive:true});
window.addEventListener('resize',navigation);
navigation();
for(const el of all('.method'))el.onclick=()=>{
  $('#methods').showModal();
  $('#methods').scrollTop=0;
};
for(const dialog of all('dialog')){
  $('.close',dialog).onclick=()=>dialog.close();
  dialog.addEventListener('click',e=>{
    const r=dialog.getBoundingClientRect();
    if(e.target===dialog && (e.clientX<r.left || e.clientX>r.right || e.clientY<r.top || e.clientY>r.bottom))dialog.close();
  });
}
const screens=all('[data-image]');
const alt={home:'Native desktop with launcher open',monitor:'Native Monitor with four core activity charts and RAM usage',files:'Native Files listing the workspace',about:'Native Settings with the About page open'};
screens.forEach(button=>{
  button.onclick=()=>{
    const name=button.dataset.image;
    choose(screens,button);
    $('#screen').src='assets/'+name+'.webp';
    $('#screen').alt=alt[name];
  };
});
$('.screen').onclick=()=>{
  $('#lightbox img').src=$('#screen').src;
  $('#lightbox img').alt=$('#screen').alt;
  $('#lightbox').showModal();
};

// Scoped fragments let each measured view travel with a shared link.
const routes = {
  timing:{mode:['filter','idle'],unit:['ns','ticks','cycles']},
  processor:{cpu:['filter','simd','counts']},
  memory:{memory:['read','copy']},
  ethernet:{size:['32','1472']}
};
function chartURL(){
  const parts=[state.tab,...Object.keys(routes[state.tab]).map(key=>state[key])];
  return location.href.split('#')[0]+'#benchmarks/'+parts.join('/');
}
function openSharedChart(){
  if(!location.hash.startsWith('#benchmarks/'))return;
  const [,tab,...values]=location.hash.split('/');
  if(!Object.hasOwn(routes,tab)) return;
  const keys=Object.keys(routes[tab]);
  if(values.length!==keys.length||keys.some((key,i)=>!routes[tab][key].includes(values[i])))return;
  if(tab==='timing' && values[0]==='idle' && values[1]==='cycles')return;
  keys.forEach((key,i)=>state[key]=values[i]);
  state.tab=tab;
  choose(tabs,document.getElementById(tab),'aria-selected');
  tabs.forEach(t=>t.tabIndex=t.id===tab?0:-1);
  render();
  $('#benchmarks').scrollIntoView({behavior:'instant'});
  navigation();
}
window.addEventListener('hashchange',openSharedChart);
openSharedChart();
const share=$('#share');
let resetShare;
share.onclick=async()=>{
  const url=chartURL();
  try{
    await navigator.clipboard.writeText(url);
    $('span',share).textContent='Link copied';
    clearTimeout(resetShare);
    resetShare=setTimeout(()=>$('span',share).textContent='Copy chart link',2200);
  }catch{
    $('#shareURL').value=url;
    $('#shareDialog').showModal();
    $('#shareURL').select();
  }
};

// Leave the finished mark on screen. No autoplay or media download for
// reduced motion, data saver, or direct links into the benchmark panel.
{
  const boot = document.getElementById('boot');
  const play = document.getElementById('replay');
  const label = play.querySelector('span');
  const motion = matchMedia('(prefers-reduced-motion: reduce)');
  const reset = () => {
    boot.pause();
    boot.load();
    play.hidden = false;
    label.textContent = 'Play boot animation';
  };
  const run = () => {
    boot.currentTime = 0;
    boot.muted = true;
    boot.play().catch(reset);
  };
  play.hidden = false;
  play.onclick = () => boot.paused ? run() : reset();
  boot.onplaying = () => {label.textContent = 'Skip animation';};
  boot.onended = () => {label.textContent = 'Replay boot animation';};
  motion.addEventListener('change', () => {if(motion.matches)reset();});
  if (!motion.matches && !navigator.connection?.saveData &&
      (!location.hash || location.hash === '#overview')) run();
}
