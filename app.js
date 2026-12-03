(() => {
  'use strict';
  const cfg = window.PSI3542_CONFIG || {}, el = id => document.getElementById(id);
  const keys = ['temp_min','temp_max','humidity_min','humidity_max'];
  const api = el('apiBaseUrl'), thing = el('thingName'), token = el('token');
  const prefix = 'psi3542.a11.';
  const getSaved = key => { try { return sessionStorage.getItem(prefix+key); } catch { return null; } };
  const save = (key,value) => { try { sessionStorage.setItem(prefix+key,value); } catch {} };
  api.value = getSaved('apiBaseUrl') || cfg.apiBaseUrl || '';
  thing.value = getSaved('thingName') || cfg.defaultThingName || 'psi3542-monitor-estufa';
  let latest = null, records = [], cursor = null, pending = null, busy = false;
  const numeric = v => typeof v === 'number' && Number.isFinite(v);
  const stamp = r => numeric(r?.ingested_at_ms) ? r.ingested_at_ms : Date.parse(r?.ingested_at || '');
  const formatTime = ms => numeric(ms) ? new Date(ms).toLocaleString('pt-BR') : '—';
  const show = (id,v) => { el(id).textContent = v ?? '—'; };
  function status(id,msg,error=false){show(id,msg);el(id).classList.toggle('error',error);}
  function endpoint(){
    let url; try { url = new URL(api.value.trim()); } catch { throw Error('Informe uma URL HTTPS válida.'); }
    if (url.protocol !== 'https:' || url.username || url.password || url.search || url.hash) throw Error('Use a URL base HTTPS, sem credenciais, consulta ou fragmento.');
    const name = thing.value.trim(); if (!/^psi3542-[A-Za-z0-9_-]+$/.test(name)) throw Error('Thing Name inválido.');
    const base = url.href.replace(/\/+$/,''); save('apiBaseUrl',base);save('thingName',name);
    return `${base}/devices/${encodeURIComponent(name)}`;
  }
  async function request(path,options={}){
    const headers = {...options.headers}; if(token.value.trim()) headers.Authorization = `Bearer ${token.value.trim()}`;
    const ctl = new AbortController(), timeout = setTimeout(()=>ctl.abort(),12000);
    try { const res = await fetch(endpoint()+path,{...options,headers,signal:ctl.signal,cache:'no-store',credentials:'omit',redirect:'error'}); const body = await res.json(); if(!res.ok) throw Error(`${res.status}: ${body.error || 'falha da API'}`); return {body,status:res.status}; }
    finally { clearTimeout(timeout); }
  }
  function updateButtons(){
    const age=latest?Date.now()-stamp(latest):Infinity;
    const fresh=age>=-5000&&age<=30000;
    el('freshness').textContent = latest?(fresh?'Ingestão recente':'Registro antigo ou horário incerto'):'Sem dados';
    el('freshness').dataset.kind = fresh?'ok':'warn';
    el('sendBtn').disabled = busy || !fresh || latest?.valid!==true || !latest?.limits || !token.value.trim() || !!pending;
    for(const id of ['refreshBtn','historyBtn','clearConfigBtn','apiBaseUrl','thingName','token']) el(id).disabled=busy;
    el('moreBtn').disabled=busy || !cursor || records.length>=600;
    el('loadLimitsBtn').disabled=busy||!latest?.limits;
  }
  function reset(){latest=null;records=[];cursor=null;pending=null;for(const k of keys)el(k).value='';renderLatest();renderHistory();status('commandStatus','Nenhum comando pendente.');status('historyStatus','Nenhum histórico consultado.');status('status','Aguardando consulta.');}
  async function action(fn){if(busy)return;busy=true;updateButtons();try{await fn();}finally{busy=false;updateButtons();}}
  function renderLatest(){
    const r=latest||{}, valid=r.valid===true, l=r.limits||{};
    show('temperature',valid&&numeric(r.temperature_c)?`${r.temperature_c} °C`:'—');show('humidity',valid&&numeric(r.humidity_pct)?`${r.humidity_pct}%`:'—');
    show('tempRange',numeric(l.temp_min)&&numeric(l.temp_max)?`Limites: ${l.temp_min}–${l.temp_max} °C`:'Limites: —');show('humRange',numeric(l.humidity_min)&&numeric(l.humidity_max)?`Limites: ${l.humidity_min}–${l.humidity_max}%`:'Limites: —');
    show('alarmState',r.alarm_state||'—');el('alarmState').dataset.kind=r.alarm_state||'';show('buzzer',r.buzzer_requested===true?'Ligado':r.buzzer_requested===false?'Desligado':'—');
    const names={temp_low:'Temperatura baixa',temp_high:'Temperatura alta',humidity_low:'Umidade baixa',humidity_high:'Umidade alta'};
    show('causes',r.causes?Object.keys(names).filter(k=>r.causes[k]===true).map(k=>names[k]).join(', ')||'Nenhuma':'—');show('measurementValidity',r.valid===true?'Válida':r.valid===false?'Inválida':'—');show('seq',r.seq);show('ingestedAt',formatTime(stamp(r)));updateButtons();
  }
  async function refresh(){await action(async()=>{status('status','Consultando…');try{const {body}=await request('/telemetry/latest');latest=body;renderLatest();status('status','Último registro consultado.');if(pending&&numeric(stamp(body))&&stamp(body)>pending.after&&body.valid===true&&keys.every(k=>body.limits?.[k]===pending.values[k])){pending=null;status('commandStatus','Limites desejados observados em telemetria posterior. Sem confirmação individual do comando.');}}catch(e){latest=null;renderLatest();status('status',`Erro: ${e.message}`,true);}});}
  function graph(id,field,range,color){
    const svg=el(id), ns='http://www.w3.org/2000/svg'; svg.replaceChildren();
    const add=(tag,attrs={},txt)=>{const n=document.createElementNS(ns,tag);for(const [k,v] of Object.entries(attrs))n.setAttribute(k,v);if(txt!==undefined)n.textContent=txt;svg.append(n);return n;};
    const ordered=records.filter(r=>numeric(stamp(r))).slice().sort((a,b)=>stamp(a)-stamp(b));
    const points=ordered.filter(r=>r.valid===true&&numeric(r[field])); if(!points.length){add('text',{x:170,y:95,'text-anchor':'middle',fill:'currentColor','font-size':12},'Sem medições válidas');return;}
    const lo=Math.min(range[0],...points.map(r=>r[field])),hi=Math.max(range[1],...points.map(r=>r[field])); const start=stamp(ordered[0]),end=stamp(ordered.at(-1)),span=Math.max(end-start,1);
    const x=r=>38+(stamp(r)-start)/span*288,y=v=>155-(v-lo)/(hi-lo)*140;
    for(let i=0;i<=4;i++){const v=lo+(hi-lo)*i/4;add('line',{x1:38,x2:326,y1:y(v),y2:y(v),stroke:'#d9e4de'});add('text',{x:32,y:y(v)+4,'text-anchor':'end','font-size':10,fill:'currentColor'},Number(v.toFixed(1)));}
    let prev=null; for(const r of ordered){if(r.valid!==true||!numeric(r[field])){prev=null;continue;}if(prev&&stamp(r)-stamp(prev)<=12000)add('line',{x1:x(prev),y1:y(prev[field]),x2:x(r),y2:y(r[field]),stroke:color,'stroke-width':1.8});add('circle',{cx:x(r),cy:y(r[field]),r:2.5,fill:color});prev=r;}
    const time=ms=>new Date(ms).toLocaleTimeString('pt-BR',{hour:'2-digit',minute:'2-digit',second:'2-digit'});add('text',{x:38,y:177,fill:'currentColor','font-size':10},time(start));add('text',{x:326,y:177,fill:'currentColor','font-size':10,'text-anchor':'end'},time(end));
  }
  function renderHistory(){
    graph('tempChart','temperature_c',[0,50],'#ad5b24');graph('humChart','humidity_pct',[0,100],'#176c92');
    const rows=el('historyRows');rows.replaceChildren();for(const r of records){const tr=document.createElement('tr');for(const v of [formatTime(stamp(r)),r.seq,r.valid===true?r.temperature_c:null,r.valid===true?r.humidity_pct:null,r.alarm_state]){const td=document.createElement('td');td.textContent=v??'—';tr.append(td);}rows.append(tr);}updateButtons();
  }
  async function history(more=false){await action(async()=>{status('historyStatus','Consultando…');try{const params=new URLSearchParams({limit:String(Math.min(60,more?600-records.length:60))});if(more&&cursor)params.set('cursor',cursor);const {body}=await request(`/telemetry/history?${params}`);if(!Array.isArray(body.items))throw Error('Resposta de histórico inválida.');const all=[...(more?records:[]),...body.items],unique=new Map();for(const r of all)unique.set(r.ingestionKey||`${stamp(r)}:${r.seq}`,r);records=[...unique.values()].slice(0,600);cursor=body.next_cursor||null;renderHistory();status('historyStatus',`${records.length} registros${records.length>=600?' · limite local atingido':cursor?' · há página anterior':''}.`);}catch(e){status('historyStatus',`Erro: ${e.message}`,true);}});}
  function validLimits(v){return keys.every(k=>Number.isInteger(v[k]))&&v.temp_min>=0&&v.temp_max<=50&&v.temp_max-v.temp_min>=3&&v.humidity_min>=0&&v.humidity_max<=100&&v.humidity_max-v.humidity_min>=5;}
  el('limitsForm').addEventListener('submit',e=>{e.preventDefault();if(el('sendBtn').disabled)return;const values=Object.fromEntries(keys.map(k=>[k,el(k).valueAsNumber]));if(!validLimits(values)){status('commandStatus','Limites inválidos: confira intervalos e valores inteiros.',true);return;}action(async()=>{status('commandStatus','Enviando…');try{const after=Math.max(Date.now(),stamp(latest));const {body,status:code}=await request('/command',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify(values)});if(code!==202||body.accepted!==true)throw Error('Aceitação não confirmada.');pending={values,after,expires:Date.now()+30000};status('commandStatus','HTTP 202: aceito pelo backend. Atualize o estado para conferir a aplicação.');}catch(e){status('commandStatus',`Erro: ${e.message}`,true);}});});
  el('loadLimitsBtn').addEventListener('click',()=>{if(latest?.limits)for(const k of keys)el(k).value=latest.limits[k]??'';});
  el('refreshBtn').addEventListener('click',refresh);el('historyBtn').addEventListener('click',()=>history());el('moreBtn').addEventListener('click',()=>history(true));
  for(const input of [api,thing,token])input.addEventListener('input',()=>{reset();updateButtons();});
  el('clearConfigBtn').addEventListener('click',()=>{for(const k of ['apiBaseUrl','thingName'])try{sessionStorage.removeItem(prefix+k);}catch{}api.value='';thing.value='';token.value='';el('auto').checked=false;reset();});
  setInterval(()=>{if(pending&&Date.now()>pending.expires){pending=null;status('commandStatus','Aplicação não confirmada no prazo. Consulte os limites antes de reenviar.',true);}updateButtons();},1000);
  setInterval(()=>{if(el('auto').checked&&api.value.trim()&&!busy)refresh();},10000);
  renderLatest();renderHistory();
})();
