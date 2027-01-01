"""Turn one or two complete meeting logs into a standalone offline comparison."""

import argparse
import json
from pathlib import Path


def write_replay(path: Path, runs: list[list[dict]]) -> None:
    if not 1 <= len(runs) <= 2:
        raise ValueError("Choose one or two meeting logs")
    for run in runs:
        if len(run) < 2 or run[0].get("event") != "start" or run[-1].get("event") != "end":
            raise ValueError("Replay requires a complete meeting log")
    if any(run[0].get("case") == "beliefs" for run in runs):
        if len(runs) != 1:
            raise ValueError("Open one belief experiment at a time")
        from belief_view import write_beliefs
        return write_beliefs(path, runs[0])
    if any(run[0].get("case") == "discussion" for run in runs):
        if len(runs) != 1:
            raise ValueError("Open a single discussion at a time")
        from discussion_view import write_discussion
        return write_discussion(path, runs[0])
    # Keep log data inert even if a spoken line contains a closing script tag.
    data = json.dumps(runs, allow_nan=False, separators=(",", ":")).replace("<", r"\u003c")
    path.write_text(PAGE.replace("/*LOGS*/", data), encoding="utf-8")


PAGE = r"""<!doctype html>
<html lang="en"><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>The meeting · vxR Studio</title>
<style>
:root{color-scheme:dark;--line:#354646;--muted:#a4b6b3;--ink:#faf5e9;--mint:#8fddcc;--rust:#ffaf88}
*{box-sizing:border-box}body{margin:auto;padding:clamp(16px,4vw,56px);max-width:1440px;background:#101b1d;
 color:var(--ink);font:15px/1.5 system-ui,sans-serif}h1,h2,p,blockquote{margin:0}
h1,h2,blockquote{font:normal clamp(32px,4.2vw,62px)/1.15 Georgia,serif}
h2{font-size:30px}blockquote{font-size:23px;margin:9px 0 12px}
small,.tag,output{font:12px/1.5 ui-monospace,monospace;color:var(--muted)}
.tag{text-transform:uppercase;letter-spacing:.1em;color:var(--accent,var(--mint))}
header,nav,.row{display:flex;align-items:center;gap:10px;flex-wrap:wrap}header,.row{justify-content:space-between}
nav{padding:16px 0;border-block:1px solid var(--line);margin:24px 0}input{flex:1;min-width:130px;accent-color:var(--mint)}
button{font:inherit;cursor:pointer;padding:6px 12px;background:#1c3033;color:inherit;border:1px solid var(--line);border-radius:6px}
button:disabled{opacity:.45;cursor:default}button:not(:disabled):hover,button:focus-visible{border-color:var(--mint)}
main{display:grid;gap:22px;grid-template-columns:repeat(auto-fit,minmax(min(100%,455px),1fr))}
section{background:#172629;padding:clamp(16px,2vw,28px);border-top:3px solid var(--accent);min-width:0;overflow-wrap:anywhere}
section+section{--accent:var(--rust)}section:first-child{--accent:var(--mint)}
article{margin:20px 0;min-height:130px}p,footer{color:var(--muted)}.warn{color:var(--rust)}.new{color:var(--mint)}
table{border-collapse:collapse;width:100%;font-size:14px;text-align:left}td,th{border-top:1px solid var(--line);padding:10px 3px}
td:last-child,th:last-child{text-align:right}td small,th small{display:block}th{font-weight:500}thead{color:var(--muted)}
.facts{margin:14px 0 24px;font-size:14px}.facts p{margin:4px 0}b{color:var(--ink);font-weight:600}
.line{display:block;font-size:14px;text-align:left;width:100%;background:none;border-color:transparent}
.line[aria-current=true]{border-color:var(--accent)}.line small{display:block}footer{margin-top:20px;font-size:13px}
@media(max-width:580px){nav input{order:1;flex-basis:100%}table,small{font-size:12px}td,th{padding:9px 1px}}
</style>
<header><div><div class="tag">vxR Studio &nbsp; / &nbsp; Crowd Lab</div><h1>The meeting</h1></div>
<p>Where can sixty guests hear a poetry reading?<br>Garden or Atrium</p></header>
<nav><button id="prev" aria-label="Previous step">←</button><output id="label" for="step"></output>
<button id="next" aria-label="Next step">→</button><input id="step" type="range" min="0" aria-label="Meeting step">
<button id="miss">Missed line</button><button id="challenge">Objection</button><button id="end">Result</button></nav>
<main></main>
<footer>Use the arrows to step through the meeting. Select any line to revisit it. Numbers identify facts in each
person’s memory. Green marks new information. Orange marks missed speech or changed votes.
Levels show simulated speech relative to noise. Only the chair’s question and the private ballots are choices.
Reports and objections use fixed lines. A hold prevents a vote for a noisy venue from becoming a booking.</footer>
<script>
"use strict";
const runs=(/*LOGS*/).map(log=>({start:log[0], turns:log.filter(e=>e.event==="turn"), end:log.at(-1)}));
const $=id=>document.getElementById(id), slider=$("step"), main=document.querySelector("main");
// Align by phase and speaker. One side can skip a repeat or the entire second ballot.
const phases=["opening","report","check","vote","challenge","revote"];
const stepKey=t=>t.phase+"-"+t.speaker;
const steps=phases.flatMap(p=>[...new Set(runs.flatMap(r=>r.turns.filter(t=>t.phase===p).map(stepKey)))]);
const last=1+steps.length;
const firstMiss=steps.findIndex(key=>runs.some(r=>r.turns.some(t=>stepKey(t)===key&&t.missed.length)));
const objection=steps.findIndex(key=>key.startsWith("challenge-"));
function add(parent,tag,text="",cls=""){
  const el=document.createElement(tag); el.textContent=text; el.className=cls; parent.append(el); return el;
}
function panel({start,turns,end},idx,step){
  const k=turns.filter(t=>steps.indexOf(stepKey(t))<step).length;
  const done=step===last, now=done?end:k?turns[k-1]:start, prev=k>1?turns[k-2]:start;
  const skipped=!done&&k&&stepKey(now)!==steps[step-1];
  const facts=Object.keys(start.facts), known=done?(turns.at(-1)||start).knowledge:now.knowledge;
  const box=add(main,"section"), title=add(box,"div","","row");
  add(title,"h2",start.case==="quiet"?"Quiet room":"Masked speech");
  add(title,"span",(idx?"B":"A")+" / "+start.policy,"tag");
  const focus=add(box,"article");
  if(done){
    add(focus,"div","Final majority · "+end.decision,"tag");
    add(focus,"blockquote",end.outcome==="Hold"?"On hold":end.decision);
    if(end.outcome==="Hold")add(focus,"p",end.decision==="Wait"?"There was no majority.":"Drilling rules out the Garden.","warn");
    add(focus,"p","Facts known across four seats · "+end.known_pairs+" / "+end.total_pairs);
    const missed=turns.filter(e=>e.missed.length).map(e=>e.speaker+" → "+e.missed.join(", "));
    add(focus,"p",missed.length?"Missed speech · "+missed.join(" · "):"Everyone heard every turn.",missed.length?"warn":"");
    const decisions=turns.filter(t=>t.diagnostic?.forward);
    const flips=decisions.filter(t=>t.diagnostic.forward!==t.diagnostic.reverse).length;
    if(decisions.length)add(focus,"p","Order-sensitive choices · "+flips+" / "+decisions.length);
  }else if(skipped){
    add(focus,"div","No corresponding turn","tag");add(focus,"blockquote","No change here.");
  }else if(!k){
    add(focus,"div","Before the meeting","tag"); add(focus,"blockquote","What does each person know?");
  }else{
    add(focus,"div",now.phase+" / "+now.speaker+" · "+now.source,"tag"); add(focus,"blockquote","“"+now.say+"”");
    if(now.diagnostic?.forward)add(focus,"p","Forward · "+now.diagnostic.forward+"   /   Reversed · "+now.diagnostic.reverse,
       now.diagnostic.forward!==now.diagnostic.reverse?"warn":"");
    const evidence=prev.knowledge[now.speaker].map(id=>start.facts[id]).join(" ");
    add(focus,"p","Prior evidence · "+(evidence||"—"));
  }
  const table=add(box,"table"), head=add(add(table,"thead"),"tr"), body=add(table,"tbody");
  for(const h of ["Seat","Facts",done?"First → final":"Reception"])add(head,"th",h);
  for(const [name,seat] of Object.entries(start.agents)){
    const row=add(body,"tr"), who=add(row,"th",name,!skipped&&name===now.speaker?"new":"");
    add(who,"small",seat.role);
    const memory=add(row,"td");
    facts.forEach((id,i)=>{
      const has=known[name].includes(id), fresh=has&&!done&&!skipped&&k&&!prev.knowledge[name].includes(id);
      add(memory,"span",has?(i+1)+" ":"· ",fresh?"new":"").title=start.facts[id];
    });
    if(done){
      const vote=end.votes[name], other=runs[1-idx];
      const first=end.first_votes?.[name]||vote, changed=first!==vote||other&&other.end.votes[name]!==vote;
      add(row,"td",first===vote?vote:first+" → "+vote,changed?"warn":"");
    }else if(skipped){add(row,"td","—");
    }else if(now.phase==="vote"||now.phase==="revote"){
      add(row,"td",name===now.speaker?"Sealed ballot":"—");
    }else{
      const missed=k&&now.missed.includes(name);
      const status=add(row,"td",!k?"—":name===now.speaker?"Speaking":missed?"Missed":now.heard.includes(name)?"Heard":"—",missed?"warn":"");
      if(k&&Number.isFinite(now.levels[name]))add(status,"small",now.levels[name].toFixed(1)+" dB");
    }
  }
  const key=add(box,"div","","facts");
  facts.forEach((id,i)=>add(key,"p",(i+1)+" · "+start.facts[id]));
  add(box,"div","Conversation","tag");
  turns.slice(0,k).forEach((t,i)=>{
    const line=add(box,"button","","line");
    const slot=steps.indexOf(stepKey(t))+1;
    line.onclick=()=>{ show(slot); document.querySelector("nav").scrollIntoView(); };
    line.setAttribute("aria-current",String(slot===step));
    add(line,"small",t.turn+" · "+t.speaker+(t.missed.length?" · missed by "+t.missed.join(", "):""),t.missed.length?"warn":"");
    add(line,"span",t.say);
  });
}
function show(k){
  slider.value=k; $("label").value=!k?"Start":k===last?"Result":"Turn "+k+" / "+(last-1);
  $("prev").disabled=!k; $("next").disabled=$("end").disabled=k===last;
  main.replaceChildren(); runs.forEach((run,i)=>panel(run,i,k));
}
slider.max=last; slider.oninput=()=>show(+slider.value);
$("prev").onclick=()=>show(+slider.value-1); $("next").onclick=()=>show(+slider.value+1);
$("end").onclick=()=>show(last); $("miss").hidden=firstMiss<0; $("miss").onclick=()=>show(firstMiss+1);
$("challenge").hidden=objection<0; $("challenge").onclick=()=>show(objection+1);
document.onkeydown=e=>{
  if(e.target!==slider&&["ArrowLeft","ArrowRight"].includes(e.key)){
    e.preventDefault(); $(e.key==="ArrowLeft"?"prev":"next").click();
  }
};
show(last);
</script></html>"""


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("logs", nargs="+", type=Path)
    parser.add_argument("-o", "--output", type=Path, default=Path("meeting.html"))
    args = parser.parse_args()
    if args.output.resolve() in (path.resolve() for path in args.logs):
        parser.error("Choose an output file separate from the meeting logs")
    write_replay(args.output, [[json.loads(line) for line in path.read_text(encoding="utf-8").splitlines()
                                if line.strip()] for path in args.logs])
