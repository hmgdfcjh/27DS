function T=checkLowVoltage27ac(ids)
% Exploratory precharged DC, J2 line RMS. Does not change config27ac limits.
% Cases specify AC voltage, DC voltage and output power. Each uses modes 1:4.
A=[24 44 200;48 80 200;12 24 50;6 12 12;24 36 200;12 85 200;...
    12 24 50;6 12 12;6 85 12;12 85 50;14 85 200;36 62 200;...
    6 12 4;12 24 16;6 12 4;12 24 16];
if nargin<1, ids=1:4*size(A,1); end
rows=cell(numel(ids),1);
for j=1:numel(ids)
    id=ids(j); mode=mod(id-1,4)+1;
    a=A(ceil(id/4),:);
    if id==41 || id==43, a(1)=22; end % 22 V single vs 14 V three phase
    fprintf('Case %d: mode %d, %g Vac, %g Vdc, %g W\n',id,mode,a);
    scaled=(id>=25 && id<=32) || id>=49;
    r=oneCase(mode,a,scaled,id>=57); r.ID=id; rows{j}=r;
    fprintf('Measured %.3f W; peak %.3f A; DC %.3f to %.3f V; edge %d; drift %.3f V\n',...
        r.Pout_W,r.Ipk_A,r.VdcMin_V,r.VdcMax_V,r.EdgePeriods,r.DCdrift_V)
end
T=struct2table(vertcat(rows{:}));
T=movevars(T,{'ID','SetDC_V','SetPower_W'},'Before','Mode');
T.BusGainScale=ones(height(T),1);
q=(T.ID>=25 & T.ID<=32) | T.ID>=49;
T.BusGainScale(q)=T.SetDC_V(q)/85;
T.Cdc_uF=2723*ones(height(T),1);
T.Cdc_uF(T.ID>=57)=2179;
end

function r=oneCase(mode,a,scaled,lowCap)
p=config27ac(mode,24);
p.Vac=a(1); p.Vdc=a(2); p.P=a(3);
% Optional rescaling is limited to the paired comparison runs.
if scaled, p.busGainScale=p.Vdc/85; end
if lowCap, p.Cdc=4*680e-6*.8+3e-6; end
p.Rload=p.Vac^2/p.P; p.Rdc=p.Vdc^2/p.P;
if p.n==2
    p.Vpk=p.Vac/sqrt(2); p.Irms=p.P/p.Vac;
else
    p.Vpk=p.Vac*sqrt(2/3); p.Irms=p.P/(sqrt(3)*p.Vac);
end
p.P0=p.P+p.n*(p.DCR+p.Ron)*p.Irms^2+p.Vdc^2/p.Rbleed;
assert(abs(p.n*p.Vpk*p.Irms/sqrt(2)-p.P)<1e-8)
m=p.name; f=fullfile(fileparts(mfilename('fullpath')),[m '.slx']);
assert(~bdIsLoaded(m),'Close the active base diagram before this offline study.')
load_system(f); cleanup=onCleanup(@()close_system(m,0));
ws=get_param(m,'ModelWorkspace'); ws.assignin('p',p);
out=sim(m); X=out.traces; r=measure27ac(p,X);
r.SetDC_V=p.Vdc; r.SetPower_W=p.P;
r.LinePk_V=max(abs(X(:,2+p.n:2+p.n+2*(p.n==3))),[],'all');
% Gate widths near the controller's duty clamps. A warning, not proof of clipping.
counts=zeros((size(X,1)-1)/p.N,p.n);
for k=1:p.n
    g=X(1:end-1,end-2*(p.n-k)-1);
    counts(:,k)=sum(reshape(g,p.N,[]),1)'+p.dead;
end
margin=min(min(counts,p.N-counts),[],2);
r.MinTicks=min(margin);
r.EdgePeriods=nnz(margin<=2*p.dead+2);
r.PkPk_pct=100*r.VdcPP_V/p.Vdc;
end
