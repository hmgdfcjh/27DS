function [t,d]=measure27ac(p,X)
% Analyse two complete 50 Hz cycles including all carrier samples.
N=p.N; M=round(2/(p.f*p.dt)); nv=1+2*(p.n==3); k=1+p.n+nv;
assert(isequal(size(X),[M+1 k+~p.rect+2*p.n]) && all(isfinite(X(:))))
dc=X(:,1); i=X(:,2:1+p.n); v=X(:,2+p.n:k);
if ~p.rect, i=-i; end % display positive power direction
rows=1:M;
assert(mean(diff(dc)==0)<0.01,'Repeated electrical samples. Check powergui sample time.')
assert(max(abs(sum(i,2)))<1e-3,'Three-wire or return current mismatch')
if p.n==3
    assert(max(abs(sum(v,2)))<1e-4,'Line-voltage sum mismatch')
    vp=(v-v(:,[3 1 2]))/3;
else
    vp=[v -v]/2;
end
% Gates are interleaved high,low in U,V,W order. Check both blanking gaps.
ibridge=zeros(M,1);
for a=1:p.n
    g=X(rows,end-2*(p.n-a)-1:end-2*(p.n-a));
    assert(all(g(:)==0 | g(:)==1) && ~any(g(:,1)&g(:,2)))
    blank=sum(g,2)==0;
    % Positive iac exits the switch node. While both gates are low,
    % negative iac commutates through the upper body diode.
    iac=(1-2*p.rect)*i(rows,a);
    high=g(:,1)>0 | (blank & iac<0);
    ibridge=ibridge+high.*iac;
    gaps=diff([false;blank;false]);
    lengths=find(gaps==-1)-find(gaps==1);
    assert(numel(lengths)==2*M/N && all(lengths==p.dead),'Wrong gate blanking time')
    assert(all(sum(diff(g)>0)==M/N),'Unexpected switching frequency')
end
t.Mode=p.mode; t.Vac_V=p.Vac; t.UV_V=rms1(v(rows,1));
t.Irms_A=max(rms1(i(rows,:))); t.Ipk_A=max(abs(i(rows,:)),[],'all');
t.Vdc_V=mean(dc(rows)); t.VdcMin_V=min(dc(rows)); t.VdcMax_V=max(dc(rows));
t.VdcPP_V=span(dc(rows)); t.VdcLFPP_V=span(mean(reshape(dc(rows),N,[]),1)');
if p.rect, iext=-dc(rows)/p.Rdc; else, iext=X(rows,k+1); end
icap=iext-ibridge-dc(rows)/p.Rbleed;
t.BusCapRms_A=rms1(icap);
t.BusCapDiff_A=rms1(diff(dc)*p.Cdc/p.dt);
[t.ILswPP_A,loc]=ripple(i,N);
if p.rect
    pac=sum(vp(rows,:).*i(rows,:),2);
    t.Pin_W=mean(pac); pout=dc(rows).^2/p.Rdc;
    t.PF=t.Pin_W/sqrt(sum(mean(vp(rows,:).^2))*sum(mean(i(rows,:).^2)));
    t.THD_pct=harmonics(i(rows,1));
    t.VacSwPP_V=NaN; t.AcCapRms_A=NaN;
else
    t.Pin_W=mean(dc(rows).*X(rows,k+1));
    if p.n==2
        pout=v(rows,1).^2/p.Rload;
    else
        pout=sum(vp(rows,:).^2,2)/p.Rload;
    end
    t.PF=NaN; t.THD_pct=harmonics(v(rows,1));
    t.VacSwPP_V=ripple(v,N);
    if p.n==2
        ic=i(rows,1)-v(rows,1)/p.Rload;
    else
        ic=(i(rows,:)-i(rows,[2 3 1])-v(rows,:)/p.Rload)/3;
    end
    t.AcCapRms_A=max(rms1(ic-v(rows,:)/p.Rac));
end
t.Pout_W=mean(pout);
t.CycleDelta_W=abs(diff(mean(reshape(pout,M/2,2))));
t.DCdrift_V=abs(diff(mean(reshape(dc(rows),M/2,2))));
% Stored energy and known resistive terms, independent check of power direction.
energy=0.5*(p.Cdc*dc([1 end]).^2+p.L*sum(i([1 end],:).^2,2));
loss=mean(dc(rows).^2)/p.Rbleed+(p.DCR+p.Ron)*sum(mean(i(rows,:).^2));
if ~p.rect
    energy=energy+0.5*p.Cac*sum(v([1 end],:).^2,2);
    loss=loss+sum(mean(v(rows,:).^2))/p.Rac;
end
t.Residual_W=t.Pin_W-t.Pout_W-loss-diff(energy)/(p.dt*M);
t.Dead_ns=p.dead*p.dt*1e9;
% The archived waveforms are for display. All metrics use the raw samples.
d.mode=p.mode; d.Vac=p.Vac;
q=M/2+1:round(2e-6/p.dt):M;
d.t=(q(:)-q(1))*p.dt; d.v=single(v(q,:)); d.i=single(i(q,:)); d.dc=single(dc(q));
a=max(0,min(M/N-5,loc-3))*N; q=a+(1:5*N);
z.t=(q(:)-q(1))*p.dt; z.v=v(q,1); z.i=i(q,1); z.dc=dc(q);
z.g=X(q,k+~p.rect+(1:2)); z.start_s=p.stop-2/p.f+a*p.dt; d.zoom=z;
end
function [pp,loc]=ripple(x,N)
% Subtract the chord between successive carrier boundaries. Keep both edges.
pp=0;
for j=1:size(x,2)
    a=reshape(x(1:end-1,j),N,[]);
    r=a-a(1,:)-(0:N-1)'/N*diff(x(1:N:end,j))';
    [m,id]=max(span(r));
    if j==1, loc=id; end
    pp=max(pp,m);
end
end
function v=span(x)
v=max(x,[],1)-min(x,[],1);
end
function r=rms1(x)
r=sqrt(mean(x.^2,1));
end
function pct=harmonics(x)
% 40 ms record, hence two FFT bins per 50 Hz harmonic.
F=abs(fft(x)); pct=100*norm(F(1+2*(2:40)))/F(3);
end
