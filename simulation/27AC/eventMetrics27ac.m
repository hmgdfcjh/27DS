function [r,d]=eventMetrics27ac(p,X,event,pre,duration,t0)
% All peaks and the timing of the first threshold crossing use full-rate data.
n=p.n; dt=p.dt; q=pre+1:size(X,1); a=1:pre; nv=1+2*(n==3);
dc=X(:,1); i=X(:,2:1+n); v=X(:,2+n:1+n+nv);
im=max(abs(i),[],2); vm=max(abs(v),[],2); last=size(X,1)-pre+1:size(X,1);
assert(max(abs(sum(i,2)))<1e-3)
if n==3, assert(max(abs(sum(v,2)))<1e-3); end
g=X(:,end-2*n+1:end);
assert(~any(g(:,1:2:end)&g(:,2:2:end),'all'),'Gate overlap')
if p.rect
    po=dc.^2/p.Rdc;
else
    po=sum(v.^2,2)/(p.Rload*nv);
end
r.Mode=p.mode; r.Vac_V=p.Vac; r.Event=string(event);
r.Set_V=p.Vdc; r.Step_ns=1e9*dt; r.Start_ms=t0*1000;
r.Duration_ms=duration*1000; r.Observed_ms=(numel(q)-1)*dt*1000;
r.Pre_W=mean(po(a)); r.PreVdc_V=mean(dc(a)); r.PreIpk_A=max(im(a));
r.PreUV_V=sqrt(mean(v(a,1).^2));
assert(abs(r.Pre_W-200)<2 && abs(r.PreUV_V-p.Vac)<.2,'Bad pre-event operating point')
r.BusMin_V=min(dc(q));r.BusMax_V=max(dc(q));r.EndBusMean_V=mean(dc(last));
r.LinePk_V=max(vm(q)); r.Ipk_A=max(im(q)); r.EndIpk_A=max(im(last));
if r.Observed_ms<20, r.EndBusMean_V=NaN; r.EndIpk_A=NaN; end
[~,k]=max(vm(q)); r.LinePk_ms=(k-1)*dt*1e3;
r.Over120_ms=first(dc(q)>=120,dt);r.Over15_ms=first(im(q)>=15,dt);
r.GatesOff_ms=NaN; r.End_W=NaN; r.Recover_ms=NaN;
if any(strcmp(event,{'off','isolate','trip','ovp','acTrip','absorb'}))
    k=find(any(g,2),1,'last'); r.GatesOff_ms=(k-pre)*dt*1000;
    assert(r.GatesOff_ms>=-1e-6 && r.GatesOff_ms<r.Observed_ms-.01,'Inhibit failed')
end
if any(strcmp(event,{'shed','zero','ovp','reduced'}))
    r.End_W=0;
elseif r.Observed_ms>=20
    r.End_W=mean(po(last));
end
if isfinite(duration) && r.Observed_ms-r.Duration_ms>=20
    % End of first trailing 20 ms window with P and Vdc both within 2%,
    % staying there until the run ends. Sample window ends every 1 ms.
    s=round(.001/dt); a0=pre+round(duration/dt); t=20:round(r.Observed_ms-r.Duration_ms);
    pc=cumsum([0;po]); vc=cumsum([0;dc]); ends=a0+t*s;
    pw=(pc(ends+1)-pc(ends+1-pre))/pre; vw=(vc(ends+1)-vc(ends+1-pre))/pre;
    ok=abs(pw-p.P)<=.02*p.P & abs(vw-p.Vdc)<=.02*p.Vdc;
    if all(ok), r.Recover_ms=20;
    elseif ok(end), r.Recover_ms=t(find(~ok,1,'last')+1); end
end
r.After60I_A=NaN;
if r.Observed_ms>=80, r.After60I_A=max(im(pre+1+round(.06/dt):end)); end
% Peak-preserving envelopes, plus raw data around the event and recovery.
nb=round(20e-6/dt); sel=1:floor((size(X,1)-1)/nb)*nb;
d.t_ms=single(((0:numel(sel)/nb-1)'*nb-pre)*dt*1e3);
d.dc=single(mean(reshape(dc(sel),nb,[]),1)');
d.i=single(max(reshape(im(sel),nb,[]),[],1)');
d.v=single(max(reshape(vm(sel),nb,[]),[],1)');
b=pre+1+(-round(.0001/dt):round(.0006/dt));
d.us=single((b(:)-pre-1)*dt*1e6);
d.fast=single([dc(b) im(b) vm(b) v(b,1) i(b,1) g(b,1:2)]);
d.caseInfo=r;
if strcmp(event,'dump'), return; end  % Report after reading the trip signal.
fprintf('%s %d %gVac: bus %.3f..%.3f, line pk %.3f, I pk %.3f, off %.5f ms, end %.2f W\n',...
    event,p.mode,p.Vac,r.BusMin_V,r.BusMax_V,r.LinePk_V,r.Ipk_A,r.GatesOff_ms,r.End_W)
end
function ms=first(b,dt)
k=find(b,1);ms=NaN;
if ~isempty(k),ms=(k-1)*dt*1e3; end
end
