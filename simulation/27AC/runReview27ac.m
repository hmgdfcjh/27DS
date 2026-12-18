function T = runReview27ac(roundNo,opts,ids,csvPath)
% Offline P1 inverter load rejection with P2 lumped protection on SLX copies.
% T=runReview27ac(1,struct('Pulse_us',350),[1:8 13 21 27],'review1.csv')
% Round 0 labels the original reference (use ids 17:24 for no active dump).
% 1:8 nominal. Pairs single/three phase at 6/12/4, 12/24/16, 24/85/200,
% 48/85/200 (line Vrms/bus V/W). 9:16 slow AC, 17:24 no dump (TVS kept).
% 25:28 single phase at UV zero. 29:36 add 100 us source stop latency,
% in pairs at 24, 48, 6, 12 Vrms respectively.
% AC_Vpk is in 6/12/14/24/36/48 order. DC_V in 12/24/36/48/60/72/85 order.
% Defaults preserve the R0/R1 experiments. R2/R3 use the options in REVIEW.md.
% These are thresholds, not setpoints. The default matrix uses 4 AC and
% 3 DC settings. The two paths compete, then the latched trip blocks PWM.
% SourceLag_us and DumpLag_us are delays relative to that same action.
% ACtau_ns is the differential sense pole BEFORE absolute value/threshold.
% Delay_us starts AFTER detection. ACtau_ns=0 preserves the legacy matrix.
% Ideal threshold sensors, precharged bus, resistive balanced loads, ideal
% control-current source, lumped TVS and diode models as in addDump27ac.
% No LTC7000, analog supply dynamics, comparator offsets, reverse recovery,
% short-circuit, SOA, contactor dynamics or actual board timing are inferred.
if nargin<1, roundNo=1; end
if nargin<2 || isempty(opts), opts=struct(); end
if nargin<3 || isempty(ids), ids=1:8; end
if nargin<4, csvPath=''; end
validateattributes(roundNo,{'numeric'},{'scalar','nonnegative','integer'})
validateattributes(ids,{'numeric'},{'vector','integer','>=',1,'<=',36})
assert(isstruct(opts) && isscalar(opts) && numel(unique(ids))==numel(ids))
o=struct('AC_Vpk',[9.73 19.45 22.74 39.11 58.57 78.03],...
    'DC_V',[13.43 26.70 39.93 53.23 66.75 80.59 94.91],...
    'Step_ns',50,'Delay_us',1,'Slow_us',20,'BusDelay_us',20,...
    'SourceLag_us',0,'DumpLag_us',0,'ACtau_ns',0,'Pulse_us',350,'Sink_Ohm',5,...
    'Path_uH',.5,'Diode_V',1,'Switch_Ohm',.032,'Cdc_uF',2723,...
    'L_uH',330,'Cac_uF',2.2,'Tail_ms',4,'Knee_V',92.1);
for f=fieldnames(opts)'
    field=f{1};
    assert(isfield(o,field),'Unknown override %s',field)
    val=opts.(field);
    validateattributes(val,{'numeric'},{'real','finite','vector','nonnegative','numel',numel(o.(field))})
    if ~ismember(field,{'SourceLag_us','DumpLag_us','ACtau_ns','Diode_V'})
        assert(all(val>0),'Non-positive %s',field)
    end
    o.(field)=val;
end
assert(o.Knee_V<121 && o.Step_ns<=100 && o.Tail_ms>=1)
rows=cell(numel(ids),1);
for j=1:numel(ids)
    s=makeCase(roundNo,ids(j),o);
    rows{j}=one(s);
    r=rows{j};
    fprintf('R%d #%d %s  mode %d  %.0f/%.0f V  %.3f W  %s cut %.2f us  line %.3f V  bus %.3f V\n',...
        r.Round,r.ID,r.Group,r.Mode,r.Vac_V,r.Set_V,r.Pre_W,r.Detector,r.Cut_us,r.LinePk_V,r.BusMax_V)
end
T=struct2table(vertcat(rows{:}));
if strlength(string(csvPath))>0, writetable(T,csvPath); end
end

function s=makeCase(roundNo,id,o)
a=[6 12 4 1 1;12 24 16 2 2;24 85 200 4 7;48 85 200 6 7];
s.Round=roundNo; s.ID=id; s.Group="nominal";
s.Mode=1+mod(id-1,2); i=1+mod(floor((id-1)/2),4);
s.Angle_deg=90; s.Delay_us=o.Delay_us; s.Tail_ms=o.Tail_ms;
s.SourceLag_us=o.SourceLag_us; s.DumpLag_us=o.DumpLag_us;
s.Scheme="backup"; s.Sink_Ohm=o.Sink_Ohm;
if id>=29
    s.Group="lateSource"; s.SourceLag_us=s.SourceLag_us+100;
elseif id>=25
    s.Group="zero"; i=id-24; s.Angle_deg=0; s.Mode=1; s.Tail_ms=max(80,s.Tail_ms);
elseif id>=17
    s.Group="lostDump"; s.Scheme="TVS"; s.Sink_Ohm=0;
elseif id>=9
    s.Group="slowAC"; s.Delay_us=o.Slow_us;
end
s.Vac_V=a(i,1); s.Set_V=a(i,2); s.SetPower_W=a(i,3);
s.Threshold_V=o.AC_Vpk(a(i,4)); s.BusTrip_V=o.DC_V(a(i,5));
s.ACtau_ns=o.ACtau_ns;
for f={'Step_ns','BusDelay_us','Pulse_us','Diode_V','Path_uH','Switch_Ohm',...
        'Knee_V','Cdc_uF','L_uH','Cac_uF'}
    s.(f{1})=o.(f{1});
end
s.Rd_Ohm=(121-s.Knee_V)/(42.1-.005);
s.Trip=true; s.RC_uF=0;
end

function r=one(s)
dt=s.Step_ns/1e9;
p=config27ac(s.Mode,24,dt);
n=p.n; p.Vac=s.Vac_V; p.Vdc=s.Set_V; p.P=s.SetPower_W;
p.busGainScale=p.Vdc/85;
p.Rload=p.Vac^2/p.P; p.Rdc=p.Vdc^2/p.P;
if n==2
    p.Vpk=p.Vac/sqrt(2); p.Irms=p.P/p.Vac;
else
    p.Vpk=p.Vac*sqrt(2/3); p.Irms=p.P/(sqrt(3)*p.Vac); p.dumpRamp=.002;
end
p.P0=p.P+n*(p.DCR+p.Ron)*p.Irms^2+p.Vdc^2/p.Rbleed;
p.nominalLC=[p.L p.Cac]; p.L=s.L_uH*1e-6;
p.Cac=s.Cac_uF*1e-6; p.Cdc=s.Cdc_uF*1e-6;
t0=round((.08+(s.Angle_deg-30*(n==3))/(360*p.f))/dt)*dt;
tail=round(s.Tail_ms*.001/dt); p.stop=t0+tail*dt;
pre=round(1/(dt*p.f)); nr=pre+1+tail;
root=fileparts(mfilename('fullpath'));
file=[tempname(pwd) '.slx']; [~,m]=fileparts(file);
assert(isvarname(m) && ~bdIsLoaded(m))
copyfile(fullfile(root,[p.name '.slx']),file)
cleanup=onCleanup(@()discard(m,file));
load_system(file)
ws=get_param(m,'ModelWorkspace'); ws.assignin('p',p);
set_param([m '/Record'],'MaxDataPoints',num(nr))
y=1000;
loaded=blk('simulink/Sources/Step','Load rejection','Time',num(t0),...
    'Before','1','After','0','SampleTime','p.dt');
if n==2, loads={'Load   UV'}; else, loads={'Load   U','Load   V','Load   W'}; end
for j=1:numel(loads)
    loadName=[m '/' loads{j}];
    set_param(loadName,'Resistance',num(p.Rload*1e9))
    a=get_param(loadName,'PortHandles');
    h=blk('spsIdealSwitchLib/Ideal Switch',sprintf('Load switch %d',j),...
        'Ron',num(p.Rload),'Rs','1e8','Cs','inf','Measurements','off');
    b=get_param(h,'PortHandles');
    wire(a.LConn(1),b.LConn(1)); wire(a.RConn(1),b.RConn(1)); link(loaded,h,1)
end
tags={'UV','VW','WU'};
for j=1:1+2*(n==3)
    input=blk('simulink/Signal Routing/From',['Sense' tags{j}],'GotoTag',tags{j});
    if s.ACtau_ns>0
        % Exact sampled RC for zero-order held inputs, y[k+1] from x[k].
        alpha=exp(-s.Step_ns/s.ACtau_ns);
        pole=blk('simulink/Discrete/Discrete Transfer Fcn',['Filter' tags{j}],...
            'Numerator',num(1-alpha),'Denominator',['[1 -' num(alpha) ']'],...
            'SampleTime','p.dt');
        link(input,pole,1); input=pole;
    end
    mag=blk('simulink/Math Operations/Abs',['Magnitude' tags{j}]); link(input,mag,1)
    if j==1, peak=mag; else, peak=either(peak,mag,['Max' tags{j}]); end
end
bus=blk('simulink/Signal Routing/From','Sense DC','GotoTag','Vdc');
acTrip=threshold(peak,'AC',s.Threshold_V,s.Delay_us);
dcTrip=threshold(bus,'DC',s.BusTrip_V,s.BusDelay_us);
fault=either(acTrip,dcTrip,'First fault');
memory=blk('simulink/Discrete/Unit Delay','State','SampleTime','p.dt');
trip=either(fault,memory,'Latch'); link(trip,memory,1)
gateMask('to_Gates',trip)
gateMask('to_Idc',delay(trip,'Source lag',s.SourceLag_us))
addDump27ac(m,p,s,nr,delay(trip,'Dump lag',s.DumpLag_us));
out=sim(m);
r=metrics(s,p,out,pre,nr);
    function h=blk(src,name,varargin)
        h=add_block(src,[m '/' name],varargin{:},'Position',[80 y 180 y+30]); y=y+55;
    end
    function wire(a,b)
        add_line(m,a,b,'autorouting','off')
    end
    function link(src,dst,k)
        u=get_param(src,'PortHandles'); v=get_param(dst,'PortHandles');
        wire(u.Outport(1),v.Inport(k))
    end
    function h=either(x,z,name)
        h=blk('simulink/Math Operations/MinMax',name,'Function','max','Inputs','2');
        link(x,h,1); link(z,h,2)
    end
    function h=delay(signal,name,us)
        ticks=round(us*1e-6/dt);
        if us==0, h=signal; return; end
        assert(ticks>=1,'Delay smaller than simulation resolution')
        h=blk('simulink/Discrete/Delay',name,'DelayLength',num(ticks),...
            'SampleTime','p.dt','InitialCondition','0'); link(signal,h,1)
    end
    function h=threshold(x,name,v,us)
        cmp=blk('simulink/Logic and Bit Operations/Compare To Constant',...
            [name ' threshold'],'relop','>=','const',num(v)); link(x,cmp,1)
        flag=blk('simulink/Signal Attributes/Data Type Conversion',[name ' flag'],...
            'OutDataTypeStr','double'); link(cmp,flag,1)
        h=delay(flag,[name ' delay'],us);
    end
    function gateMask(target,signal)
        mask=blk('simulink/Math Operations/Sum',['Permit_' target],'Inputs','+-');
        oneV=blk('simulink/Sources/Constant',['One_' target],'Value','1');
        link(oneV,mask,1); link(signal,mask,2)
        to=get_param([m '/' target],'PortHandles');
        old=get_param(to.Inport,'Line'); prior=get_param(old,'SrcPortHandle');
        delete_line(old);
        gate=blk('simulink/Math Operations/Product',['Mask_' target]);
        hp=get_param(gate,'PortHandles');
        wire(prior,hp.Inport(1));link(mask,gate,2);wire(hp.Outport(1),to.Inport)
    end
end

function r=metrics(s,p,out,pre,nr)
X=out.traces; n=p.n; dt=p.dt;
assert(size(X,1)==nr && all(isfinite(X(:))))
v=X(:,2+n:2+n+2*(n==3)); vm=max(abs(v),[],2); dc=X(:,1);
i=X(:,2:1+n); g=X(:,end-2*n+1:end);
assert(max(abs(sum(i,2)))<1e-3 && ~any(g(:,1:2:end)&g(:,2:2:end),'all'))
if n==3, assert(max(abs(sum(v,2)))<1e-3); end
a=1:pre; q=pre+1:nr;
r=s; r.Pre_W=mean(mean(v(a,:).^2,2))/p.Rload;
r.PrePeak_V=max(vm(a)); r.PreUV_V=sqrt(mean(v(a,1).^2));
r.PreBusMin_V=min(dc(a)); r.PreBusMax_V=max(dc(a));
r.LinePk_V=max(vm(q)); r.BusMax_V=max(dc(q)); r.BusMin_V=min(dc(q));
r.Ipk_A=max(abs(i(q,:)),[],'all');
r.BusLimitExceeded=double(r.BusMax_V>=100);
r.Detect_us=NaN; r.Cut_us=NaN; r.Detector="none"; r.SourceOff_us=NaN;
r.DumpOn_us=NaN; r.Open_A=NaN; r.AfterPulse_V=NaN;
r.sink_A=0; r.sink_mJ=0; r.sink_W=0; r.tvs_mJ=0;
if s.ACtau_ns>0
    alpha=exp(-s.Step_ns/s.ACtau_ns);
    vf=filter([0 1-alpha],[1 -alpha],v);
    ac=first(max(abs(vf),[],2)>=s.Threshold_V);
else
    ac=first(vm>=s.Threshold_V);
end
dcStart=first(dc>=s.BusTrip_V);
acCut=ac+round(s.Delay_us*1e-6/dt); dcCut=dcStart+round(s.BusDelay_us*1e-6/dt);
k=min(acCut,dcCut);
if k<=nr
    if acCut<=dcCut, r.Detector="AC"; h=ac; else, r.Detector="DC"; h=dcStart; end
    r.Detect_us=(h-pre-1)*dt*1e6; r.Cut_us=(k-pre-1)*dt*1e6;
    ks=k+round(s.SourceLag_us*1e-6/dt);
    assert(ks<=nr && ~any(g(k:end,:),'all') && ~any(X(ks:end,end-2*n)),...
        'Trip not effective inside the observation window.')
    r.SourceOff_us=(ks-pre-1)*dt*1e6;
end
% addDump27ac logs its input as 'cut', which may lag the gate trip.
kd=k+round(s.DumpLag_us*1e-6/dt);
assert(all(out.cut(:)==((1:nr)'>=kd)),'Unexpected latch state, possibly a startup trip')
r.PreValid=double(k>pre && abs(r.Pre_W-p.P)<.01*p.P && abs(r.PreUV_V-p.Vac)<.2);
if s.Sink_Ohm>0 && kd<=nr
    on=out.pulseOn(:); z=out.sinkUV(:); ke=kd+round(s.Pulse_us*1e-6/dt);
    assert(ke>kd && ke<=nr && all(isfinite(z)) && all(on==((1:nr)'>=kd & (1:nr)'<ke)))
    r.DumpOn_us=(kd-pre-1)*dt*1e6;
    r.Open_A=abs(z(ke-1)); r.AfterPulse_V=max(vm(ke:end));
    r.sink_A=max(abs(z(kd:ke-1))); r.sink_W=r.sink_A^2*s.Sink_Ohm;
    r.sink_mJ=1e3*dt*s.Sink_Ohm*sum(z(kd:ke-1).^2);
end
tags={'UV','VW','WU'};
for j=1:size(v,2)
    current=out.get(['tvs' tags{j}]); power=v(q,j).*current(q);
    assert(all(isfinite(power)) && min(power)>-1e-4)
    r.tvs_mJ=r.tvs_mJ+1e3*dt*sum(power);
end
end
function k=first(test)
k=find(test,1);
if isempty(k), k=Inf; end
end
function s=num(v)
s=sprintf('%.16g',v);
end
function discard(m,file)
if bdIsLoaded(m), close_system(m,0); end
if isfile(file), delete(file); end
end
