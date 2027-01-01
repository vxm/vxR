"""Build a read-only, offline replay from a completed belief experiment."""

import json
from pathlib import Path


def write_beliefs(path: Path, events: list[dict]) -> None:
    if (len(events) < 3 or events[0].get("event") != "start"
            or events[-1].get("event") != "end"):
        raise ValueError("The belief replay needs a complete log")
    turns = [e for e in events if e.get("event") == "speech"]
    if not turns or [e["turn"] for e in turns] != list(range(1, len(turns) + 1)):
        raise ValueError("Expected consecutive speech turns")
    # Only include the observer journal. Keep all model text inert, even literal HTML.
    weaker = next((e for e in events if e.get("event") == "weaken"), None)
    inputs = {e["request_id"]: e["observation"] for e in events if e["event"] == "request"}
    margins = {}
    for e in events:
        if e["event"] == "response" and "combined_margin" in e["diagnostic"]:
            margins.setdefault(e["stage"], {})[e["speaker"]] = e["diagnostic"]["combined_margin"]
    data = json.dumps(dict(start=events[0], turns=turns, end=events[-1], weaker=weaker,
                           inputs=inputs, margins=margins),
                      allow_nan=False, separators=(",", ":")).replace("<", r"\u003c")
    path.write_text(PAGE.replace("/*DATA*/", data), encoding="utf-8")


PAGE = r"""<!doctype html>
<html lang="en">
<meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1">
<title>Private beliefs · vxR Crowd Lab</title>
<style>
:root{--ink:#202f34;--mute:#475e60;--accent:#096253;--rust:#943d21;--line:#cdd6ce;--pale:#e5f0e8}
*{box-sizing:border-box}
body{max-width:1320px;margin:auto;padding:clamp(14px,3vw,42px);background:#faf9f3;color:var(--ink);
 font:16px/1.45 system-ui,sans-serif;overflow-wrap:anywhere;font-variant-numeric:tabular-nums}
h1,h2,blockquote,p{margin:0}h1,h2,blockquote{font-family:Georgia,serif;font-weight:400}
h1{font-size:clamp(32px,4vw,58px);line-height:1.08;margin:11px 0}
h2{font-size:26px;line-height:1.2;margin-bottom:10px}
blockquote{font-size:clamp(21px,2vw,26px);line-height:1.3;margin:12px 0}
.label,small{display:block;font:12px/1.5 ui-monospace,monospace;color:var(--mute)}
.label{letter-spacing:.08em;color:var(--accent);text-transform:uppercase;font-weight:700}
.note{color:var(--mute);font-size:14px}button{font:inherit;font-size:14px;background:none;cursor:pointer;
 color:var(--accent);border:1px solid var(--line);border-radius:5px;padding:7px 10px}
button:disabled{opacity:.4;cursor:default}button:enabled:hover{border-color:var(--accent)}
button[aria-pressed=true]{background:var(--ink);color:white;border-color:var(--ink)}
:focus-visible{outline:3px solid var(--rust);outline-offset:2px}
nav{display:flex;flex-wrap:wrap;align-items:center;gap:8px;padding:14px 0;margin:22px 0;
 border-block:1px solid var(--line)}input{flex:1;min-width:100px;accent-color:var(--accent)}
.cols{display:grid;grid-template-columns:1fr 1fr;gap:clamp(20px,3vw,42px)}section{min-width:0}
article{background:var(--pale);border-top:3px solid var(--accent);padding:18px}
#speaker{margin-bottom:0}#records{margin:20px 0 0}.record{padding:10px 0;border-top:1px solid var(--line)}
.seats{display:grid;grid-template-columns:repeat(4,1fr);gap:4px;margin:10px 0}
.seats button{padding:7px 1px;min-width:0}.seats b{display:block;font-size:16px}
.fact{padding:9px 0;border-bottom:1px solid var(--line)}.row{display:flex;align-items:baseline;gap:6px;justify-content:space-between}
.track{background:#dfe6df;height:5px;margin:6px 0;position:relative}.bar{height:100%;background:var(--accent)}
.track::after{content:"";position:absolute;left:var(--cut);top:-2px;height:9px;border-left:2px solid var(--ink)}
.below{background:#ad6638}.delta{color:var(--rust);font-weight:bold}
#results{border-top:2px solid var(--ink);margin:28px 0;padding-top:22px}
#rating{width:100%;margin:8px 0;accent-color:var(--accent)}
#whatif{background:var(--pale);padding:16px;margin-top:16px}
table{width:100%;border-collapse:collapse;text-align:left;margin:12px 0;font-size:14px}
th,td{border-bottom:1px solid var(--line);padding:8px 3px}th[scope=row]{font-weight:500;width:34%}
thead th{color:var(--mute)}summary{cursor:pointer;color:var(--accent);margin-top:14px}
footer{border-top:1px solid var(--line);padding-top:15px;margin-top:22px}
pre{white-space:pre-wrap;overflow-wrap:anywhere;font:13px/1.5 ui-monospace,monospace}
@media(max-width:860px){.cols{grid-template-columns:1fr}input{flex-basis:100%;order:1}}
@media(max-width:500px){table,.seats button,button{font-size:12px}th,td{padding:7px 1px}
 th[scope=row]{width:29%}.seats b{font-size:14px}output{font-size:13px}nav{gap:5px}button{padding:7px}}
</style>
<header><div class="label">vxR &nbsp; / &nbsp; Crowd Lab &nbsp; / &nbsp; Rocket-Next</div>
<h1>Who changed their mind?</h1>
<p id="format"></p>
<p class="note">Step through the exchange. Select a person to inspect their sources. Only shared records update confidence.
The model writes the dialogue and votes separately.</p></header>
<nav aria-label="Meeting timeline">
<button id="back" aria-label="Previous turn">←</button><output id="index" for="seek"></output>
<button id="next" aria-label="Next turn">→</button>
<input id="seek" type="range" aria-label="Meeting turn" min="0" value="0">
<button id="miss">Missed report</button><button id="relay">Relay</button><button id="last">End</button>
</nav>
<main class="cols">
<section aria-live="polite">
<article><span id="stage" class="label"></span><h2 id="speaker"></h2>
<blockquote id="quote"></blockquote><p class="note" id="heard"></p></article>
<div id="records"></div>
<details id="sourceInput" hidden><summary>What the speaker received</summary><pre id="prompt"></pre></details></section>
<section><h2>Private beliefs</h2><p class="note">Each name shows the rule’s current recommendation.</p>
<div class="seats" id="seats"></div><p class="note" id="cut"></p>
<div id="beliefs" aria-live="polite"></div></section>
</main>
<div class="cols" id="results">
<section><h2>Rocket-Next ballots</h2><p class="note">Completed run · Bold marks a change from the opening vote.
A star means the raw choice flipped when the two options switched places. Each vote combines both orders.</p>
<table id="votes" aria-label="Private model votes"></table>
<p class="note">The last two rows repeat the vote with final evidence alone or with the initial evidence and the full conversation each voter heard.</p>
<details open id="checks" hidden><summary>Retest the model without conversation</summary>
<p class="note">Each row varies the evidence alone. Bold marks a change from the model’s evidence-only ballot.</p>
<table id="probes" aria-label="Model votes under evidence changes"></table></details>
<details id="scores" hidden><summary>Inspect the model’s score differences</summary>
<p class="note">Garden minus Atrium, summed over both option orders. Positive favors Garden. These logit differences measure preference, not confidence in a fact.</p>
<table id="margins" aria-label="Combined score differences"></table></details></section>
<section><h2>Which sources mattered?</h2><p class="note" id="policy"></p>
<table id="outcomes" aria-label="Rule recommendations"></table>
<div id="whatif" hidden>
<label for="rating"><b>Try a different drilling notice reliability</b></label>
<input type="range" id="rating" min="50" max="99.9" step="0.1">
<output for="rating" id="recalculated" aria-live="polite"></output>
<p class="note">Final evidence · All four seats · Rule only. The recorded model votes stay fixed.</p>
</div>
<details open><summary>Recalculate the rule with different evidence</summary>
<p class="note">Removing a record also removes every copy. Bold marks a change from the final rule recommendation. These are calculations without a model call.</p>
<table id="drop" aria-label="Rule recommendations under evidence changes"></table></details></section>
</div>
<footer class="note">Observer replay · The vote and source tables stay fixed as you step through the conversation.
Confidence comes from the scenario’s source ratings. A changed vote alone cannot establish persuasion.
<small id="stats"></small></footer>
<script type="application/json" id="data">/*DATA*/</script>
<script>
"use strict";
const $=id=>document.getElementById(id);
const {start,turns,end,weaker,inputs,margins}=JSON.parse($("data").textContent);
$("format").textContent="A poetry reading · "+(start.likely_first?"More likely condition first":"Fixed wording for every fact");
const names=Object.keys(start.agents), frames=[start,...turns], seek=$("seek");
const pct=v=>(v*100).toFixed(1).replace(/\.0$/,"")+"%";
const signed=s=>s.supports?"supports":"disputes";
function add(parent,tag,text,cls=""){
  const el=document.createElement(tag);el.textContent=text;el.className=cls;parent.append(el);return el;
}
function recommendations(frame){
  return Object.fromEntries(names.map(n=>[n,frame.states[n].recommendation]));
}
function table(id,heading,rows,baseline){
  const el=$(id), head=add(add(el,"thead",""),"tr",""), body=add(el,"tbody","");
  for(const title of [heading,...names])add(head,"th",title).scope="col";
  for(const [title,values,unstable=[]] of rows){
    const row=add(body,"tr","");add(row,"th",title).scope="row";
    for(const n of names)add(row,"td",values[n]+(unstable.includes(n)?" *":""),values[n]!==baseline[n]?"delta":"");
  }
}
const labels={initial:"Opening",round1:"Round 1",final:"Final",evidence_only:"Evidence only",initial_with_chat:"Initial + chat"};
table("votes","Vote",Object.entries(labels).map(([k,title])=>[title,end.votes[k],end.unstable[k]]),end.votes.initial);
const last=turns.at(-1), first=turns.filter(t=>t.round===1).at(-1);
table("outcomes","Rule",[["Opening",recommendations(start)],["Round 1",recommendations(first)],
  ["Final",recommendations(last)]],recommendations(start));
const changedSource=id=>"No "+start.sources[id].label;
const changedWeight=weaker?start.sources[weaker.source].label+" at "+pct(weaker.reliability):"Lower reliability";
if(Object.keys(margins).length){
  $("scores").hidden=false;
  const rows=Object.entries(margins).map(([stage,values])=>{
    const title=labels[stage]||(stage==="weaker_notice"?changedWeight:changedSource(stage.replace("without_","")));
    return [title,Object.fromEntries(names.map(name=>[name,values[name].toFixed(3)]))];
  });
  table("margins","Score",rows,rows[0][1]);
}
const controls=Object.entries(end.controls).map(([id,v])=>[changedSource(id),v]);
if(weaker)controls.push([changedWeight,recommendations(weaker)]);
table("drop","Change",controls,recommendations(last));
// What-if analysis is local to the page. Change one record in the final file,
// without editing a state, querying the model or applying a relay a second time.
const rating=$("rating"), finalState=last.states[names[0]];
if(start.sources.notice&&finalState.sources.includes("notice")&&names.every(n=>
    last.states[n].sources.length===finalState.sources.length&&
    finalState.sources.every(id=>last.states[n].sources.includes(id)))){
  $("whatif").hidden=false;
  rating.value=100*start.sources.notice.reliability;
  rating.oninput=()=>{
    const reliability=Number(rating.value)/100;
    let logOdds=0;
    for(const id of finalState.sources){
      const s=start.sources[id];
      if(s.fact!==start.sources.notice.fact)continue;
      const r=id==="notice"?reliability:s.reliability;
      logOdds+=(s.supports?1:-1)*Math.log(r/(1-r));
    }
    const quiet=1/(1+Math.exp(-logOdds));
    const p={...finalState.probabilities,[start.sources.notice.fact]:quiet};
    const qualifies=v=>[p.guests,p[v+"_seats"],p[v+"_quiet"]].every(x=>x>=start.threshold);
    const decision=qualifies("garden")?"Garden":qualifies("atrium")?"Atrium":"Wait";
    $("recalculated").textContent=pct(reliability)+" reliable · "+pct(quiet)+" chance of quiet in the Garden · "+decision;
  };
  rating.oninput();
}
if(end.probes){
  $("checks").hidden=false;
  const probes=Object.entries(end.probes).map(([id,p])=>[id==="weaker_notice"?changedWeight:changedSource(id),p.votes,p.unstable]);
  table("probes","Change",probes,end.votes.evidence_only);
}
$("policy").textContent="The rule requires "+pct(start.threshold)+" confidence in attendance, capacity and quiet. It prefers the Garden if both qualify. Bold marks changes from the opening.";
$("stats").textContent=[end.peak_mib&&end.peak_mib+" MiB peak RSS",end.elapsed_ms&&(end.elapsed_ms/1000).toFixed(1)+" seconds"].filter(Boolean).join(" · ");
document.documentElement.style.setProperty("--cut",pct(start.threshold));
let seat=names[0], index=0;
for(const name of names){
  const button=add($("seats"),"button","");add(button,"b",name);add(button,"span","");
  button.onclick=()=>{seat=name;updateSeat()};
}
function updateSeat(){
  const frame=frames[index], state=frame.states[seat], prior=frames[Math.max(index-1,0)].states[seat];
  names.forEach((name,i)=>{
    const btn=$("seats").children[i];btn.setAttribute("aria-pressed",String(name===seat));
    btn.lastChild.textContent=frame.states[name].recommendation;
  });
  $("cut").textContent=seat+" · "+start.agents[seat].role+" · Mark at "+pct(start.threshold);
  const box=$("beliefs");box.replaceChildren();
  for(const [key,fact] of Object.entries(start.facts)){
    const p=state.probabilities[key], before=prior.probabilities[key];
    const card=add(box,"div","","fact"), row=add(card,"div","","row");
    add(row,"b",fact);add(row,"span",before===p?pct(p):pct(before)+" → "+pct(p),before===p?"":"delta");
    const bar=add(add(card,"div","","track"),"div","",p>=start.threshold?"bar":"bar below");bar.style.width=pct(p);
    const ids=state.sources.filter(id=>start.sources[id].fact===key);
    if(!ids.length)add(card,"small","No record yet");
    for(const id of ids){
      const src=start.sources[id], arrival=frames.findIndex(f=>f.states[seat].sources.includes(id));
      const via=arrival===0?"opening":frames[arrival].speaker+" · turn "+arrival;
      add(card,"small",src.label+" · "+signed(src)+" · "+pct(src.reliability)+" reliability · "+via,
          arrival===index&&index?"delta":"");
    }
  }
}
function show(i){
  index=i;seek.value=i;$("index").value=i?"Turn "+i+" / "+turns.length:"Start";
  $("back").disabled=!i;$("next").disabled=i===turns.length;
  const t=frames[i], area=$("records");area.replaceChildren();
  $("prompt").textContent=inputs[t.request_id]||"";
  $("sourceInput").hidden=!i||!inputs[t.request_id];
  $("stage").textContent=i?"Round "+t.round+" · "+start.agents[t.speaker].role:"Opening";
  $("speaker").textContent=i?t.speaker:"Before the first report";
  $("quote").textContent=i?t.say:"Which venue can seat everyone in quiet?";
  $("heard").textContent=i?"Heard by "+(t.heard.join(", ")||"nobody")+
    (t.missed.length?" · Missed by "+t.missed.join(", "):"")+
    (t.diagnostic?.stop==="limit"?" · Token limit reached":t.diagnostic?.stop==="newline"?" · Stopped at newline":""):"Each person begins with their own records.";
  if(i){
    add(area,"h2",t.cards.length?"Shared evidence":"No records shared");
    for(const id of t.cards){
      const s=start.sources[id], card=add(area,"div","","record");
      add(card,"b",s.label+" · "+pct(s.reliability)+" reliability");
      add(card,"p",s.claim||((s.supports?"Supports":"Disputes")+" “"+start.facts[s.fact]+"”"));
      for(const u of t.updates.filter(u=>u.source===id)){
        const status=u.status==="added"?pct(u.before)+" → "+pct(u.after):u.status==="missed"?"Missed":"Already counted";
        add(card,"small",u.agent+" · "+status,u.status==="missed"?"delta":"");
      }
    }
    for(const name of names){
      const a=frames[i-1].states[name].recommendation,b=t.states[name].recommendation;
      if(a!==b)add(area,"p",name+" · "+a+" → "+b,"delta");
    }
  }
  updateSeat();
}
const missed=turns.find(t=>t.missed.length);
const relay=missed&&turns.find(t=>t.turn>missed.turn&&t.cards.some(id=>missed.cards.includes(id)));
for(const [id,t] of [["miss",missed],["relay",relay],["last",last]]){
  $(id).hidden=!t;$(id).onclick=()=>{if(missed&&id!=="last")seat=missed.missed[0];show(t.turn)};
}
seek.max=turns.length;seek.oninput=()=>show(+seek.value);
$("back").onclick=()=>show(index-1);$("next").onclick=()=>show(index+1);
document.onkeydown=e=>{
  if(e.target===seek||e.target===rating||e.altKey||e.metaKey||e.ctrlKey)return;
  if(e.key==="ArrowLeft")$("back").click();
  if(e.key==="ArrowRight")$("next").click();
};
show(0);
</script></html>"""
