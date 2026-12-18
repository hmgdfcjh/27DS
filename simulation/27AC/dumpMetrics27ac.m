function [r,d]=dumpMetrics27ac(s,p,out,pre,r,d)
% Integrate each physical branch individually, before taking maxima.
X=out.traces; dt=p.dt; n=p.n; nv=1+2*(n==3);
v=X(:,2+n:1+n+nv); vm=max(abs(v),[],2);
tags={'UV','VW','WU'}; q=pre+1:size(X,1);
b=pre+1+(-round(.0001/dt):round(.0006/dt)); a=1:pre;
r=copyfields(s,r); r.End_W=0;
r.PrePeak_V=max(vm(a)); r.Peak_pu=r.LinePk_V/(sqrt(2)*p.Vac);
r.Detect_us=NaN; r.Cut_us=NaN;
if s.Trip
    cut=out.cut; assert(all(~cut(a)) && all(diff(cut)>=0),'Premature or unlatched trip');
    k=find(cut,1); h=find(vm>=s.Threshold_V,1);
    if s.BusTrip_V>0
        hdc=find(X(:,1)>=s.BusTrip_V,1);
        assert(~isempty(hdc) && (isempty(h) || hdc+round(20e-6/dt)<h+round(s.Delay_us*1e-6/dt)))
        h=hdc;
    end
    if ~isempty(k)
        delay=s.Delay_us; if s.BusTrip_V>0, delay=20; end
        assert(~isempty(h) && k-h==round(delay*1e-6/dt))
        r.Detect_us=(h-pre-1)*dt*1e6; r.Cut_us=(k-pre-1)*dt*1e6;
        assert(~any(X(k:end,end-2*n+1:end),'all'),'Gate mask failed')
        if s.StopDC, assert(~any(X(k:end,end-2*n)),'DC supply still commanded'); end
        r.GatesOff_ms=r.Cut_us/1000;
    else
        assert(isempty(h) || h+round(s.Delay_us*1e-6/dt)>size(X,1))
    end
end
r.EndLine_V=vm(end); r.TailPeak_V=max(vm(end-round(.5e-3/dt):end));
r.BusGain_mJ=500*p.Cdc*(X(end,1)^2-X(pre,1)^2);
r.InitialL_mJ=500*p.L*sum(X(pre,2:n+1).^2);
r.PreLoss_W=0; r.Esum_mJ=0; r.MaxBranch_mJ=0;
r.BranchPk_A=0; r.BranchPk_W=0;
kinds={'rc','tvs','sink'}; enabled=[s.RC_uF s.Knee_V s.Sink_Ohm]>0;
d.volts=single(v(b,:)); d.branches=struct();
for t=1:3
    kind=kinds{t}; totals=zeros(1,nv); ipk=totals; ppk=totals; normal=totals;
    if enabled(t)
        count=nv;
        if t==3 && any(s.Scheme==["bridge" "backup"]), count=1; end
        currents=zeros(numel(b),count,'single');
        totals=zeros(1,count); ipk=totals; ppk=totals; normal=totals;
        for j=1:count
            z=out.get([kind tags{j}]); assert(numel(z)==size(X,1) && all(isfinite(z)))
            currents(:,j)=single(z(b)); ipk(j)=max(abs(z(q)));
            switch kind
                case 'rc'
                    power=z.^2*s.RC_Ohm;
                case 'tvs'
                    power=z.*v(:,j);
                    assert(min(power)>-1e-4,'TVS polarity')
                case 'sink'
                    % Exclude numerical snubber leakage from the hardware estimate.
                    if isfield(s,'Pulse_us')
                        on=out.pulseOn;
                        assert(nnz(on)==round(s.Pulse_us*1e-6/dt) && find(on,1)==k)
                        assert(all(on(k:k+nnz(on)-1)==1))
                        r.Open_A=abs(z(k+nnz(on)-1));
                        r.AfterPulse_V=max(vm(k+nnz(on):end));
                    else
                        on=cut;
                    end
                    power=z.^2*s.Sink_Ohm.*on;
            end
            normal(j)=mean(power(a)); ppk(j)=max(power(q)); totals(j)=dt*1e3*sum(power(q));
            if abs(normal(j))<1e-9, normal(j)=0; end
            if abs(totals(j))<1e-8, totals(j)=0; ipk(j)=0; ppk(j)=0; end
        end
        d.branches.(kind)=struct('i',currents,'mJ',totals,'pkA',ipk,'pkW',ppk,'normalW',normal);
    end
    r.([kind '_mJ'])=sum(totals); r.([kind '_A'])=max(ipk); r.([kind '_W'])=max(ppk);
    r.PreLoss_W=r.PreLoss_W+sum(normal); r.Esum_mJ=r.Esum_mJ+sum(totals);
    r.MaxBranch_mJ=max(r.MaxBranch_mJ,max(totals));
    r.BranchPk_A=max(r.BranchPk_A,max(ipk)); r.BranchPk_W=max(r.BranchPk_W,max(ppk));
end
d.caseInfo=r;
fprintf('#%d %s %.2f V / cut %.2f us / %.2f A / %.2f mJ / %.3f W pre\n',...
    r.ID,r.Scheme,r.LinePk_V,r.Cut_us,r.BranchPk_A,r.Esum_mJ,r.PreLoss_W)
end
function dest=copyfields(src,dest)
names=fieldnames(src);
for k=1:numel(names), dest.(names{k})=src.(names{k}); end
end
