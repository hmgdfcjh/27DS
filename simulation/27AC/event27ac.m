function [r,d]=event27ac(mode,Vac,event,dt,Vset,study)
% A single offline fault-injection test on a disposable copy of a P1 model.
% Example: [r,d]=event27ac(1,24,'shed');  See runEvents27ac for the matrix.
if nargin<4, dt=50e-9; end
if nargin<5, Vset=100; end
p=config27ac(mode,Vac,dt); n=p.n; p.Vdc=Vset;
p.Rdc=p.Vdc^2/p.P; p.P0=p.P+n*(p.DCR+p.Ron)*p.Irms^2+p.Vdc^2/p.Rbleed;
% UV maximum: 90 degrees single phase, 60 degrees (phase U) three-phase.
t0=0.08+1/(4*p.f)-(n==3)/(12*p.f);
duration=inf; tail=.080;
isDump=strcmp(event,'dump');
withTrip=isDump && study.Trip;
switch event
    case 'dump'
        assert(~p.rect && study.Mode==mode && study.Vac_V==Vac);
        t0=t0+(study.Angle_deg-90)/(360*p.f);
        tail=study.Tail_ms*1e-3;
        if n==3, p.dumpRamp=.002; end
        p.nominalLC=[p.L p.Cac];
        p.L=study.L_uH*1e-6; p.Cac=study.C_uF*1e-6; p.Cdc=study.DC_uF*1e-6;
    case 'shed'
    case {'acTrip','absorb'}
        assert(~p.rect); tail=.004;
    case 'reduced'
        p.nominalLC=[p.L p.Cac]; p.L=270e-6; p.Cac=2.09e-6; p.Cdc=2179e-6;
    case 'zero'
        t0=t0-1/(4*p.f);
    case {'partial','longStep'}
        duration=.040; tail=.080;
        if strcmp(event,'longStep'), tail=.220; end
    case 'dcLoss'
        assert(~p.rect); duration=.020; tail=.100;
    case 'overload'
        duration=.020; tail=.080;
    case {'sag','phaseU'}
        assert(p.rect); duration=.020; tail=.080;
    case 'off'
        if p.rect, tail=.110; end
    case 'isolate'
        assert(~p.rect);
    case {'fault','trip'}
        assert(~p.rect); duration=.00030; tail=.002;
    case 'ovp'
        assert(p.rect);
    otherwise
        error('Unknown event: %s',event)
end
t0=round(t0/dt)*dt; t1=t0+duration; obs=tail;
if isfinite(duration), obs=obs+duration; end
p.stop=t0+obs; pre=round(.02/dt);
root=fileparts(mfilename('fullpath')); tmp=tempname; mkdir(tmp)
[~,key]=fileparts(tmp); m=['ev' key];
tempFile=fullfile(tmp,[m '.slx']);
copyfile(fullfile(root,[p.name '.slx']),tempFile);
cleanup=onCleanup(@()discard(m,tempFile,tmp));
load_system(tempFile); ws=get_param(m,'ModelWorkspace'); ws.assignin('p',p);
nr=pre+round(obs/dt)+1;
set_param([m '/Record'],'MaxDataPoints',num2str(nr));
y=1000;
pulse=block('simulink/Sources/Step','Event starts','Time',num(t0),'Before','0','After','1','SampleTime','p.dt');
if isfinite(t1)
    stop=block('simulink/Sources/Step','Restore','Time',num(t1),'Before','0','After','1','SampleTime','p.dt');
    pulse=combine('simulink/Math Operations/Sum','Event window',pulse,stop,'Inputs','+-');
end
switch event
    case 'dcLoss'
        one=block('simulink/Sources/Constant','Online','Value','1');
        supply=combine('simulink/Math Operations/Sum','Supply available',one,pulse,'Inputs','+-');
        intercept('to_Idc',supply)
    case {'shed','zero','partial','longStep','ovp','overload','acTrip','absorb','reduced','dump'}
        if p.rect
            loads={'DC load'}; R=p.Rdc;
        elseif n==2
            loads={'Load   UV'}; R=p.Rload;
        else
            loads={'Load   U','Load   V','Load   W'}; R=p.Rload;
        end
        if strcmp(event,'overload')
            fixed=1; enable=pulse; conductance=.5;
        else
            fixed=.2*any(strcmp(event,{'partial','longStep'})); conductance=1-fixed;
            one=block('simulink/Sources/Constant','One','Value','1');
            enable=combine('simulink/Math Operations/Sum','Loaded',one,pulse,'Inputs','+-');
        end
        for j=1:numel(loads)
            h=get_param([m '/' loads{j}],'Handle');
            set_param(h,'Resistance',num(R/max(fixed,1e-9)));
            z=get_param(h,'PortHandles');
            shunt(z.LConn(1),z.RConn(1),R/conductance,enable,j)
        end
    case {'fault','trip'}
        a=get_param([m '/I_U'],'PortHandles'); b=get_param([m '/I_V'],'PortHandles');
        shunt(a.LConn(1),b.LConn(1),.1,pulse,1)
    case {'sag','phaseU'}
        % Replace ideal sinusoidal voltage sources, preserving their floating neutral.
        if n==2, names={'AC   UV'}; else, names={'AC   U','AC   V','AC   W'}; end
        for j=1:numel(names)
            old=[m '/' names{j}]; hp=get_param(old,'PortHandles');
            pos=get_param(old,'Position'); orient=get_param(old,'Orientation');
            h=block('spsControlledVoltageSourceLib/Controlled Voltage Source',...
                sprintf('Programmable%d',j),'Initialize','off','Orientation',orient);
            ports=get_param(h,'PortHandles');
            connect(hp.LConn(1),ports.LConn(1)); connect(hp.RConn(1),ports.RConn(1));
            delete_block(old); set_param(h,'Position',pos)
            src=block('simulink/Sources/Sine Wave',sprintf('Phase%d',j),...
                'Frequency','2*pi*p.f','Amplitude',num(p.Vpk*(1+(n==2))),...
                'Phase',num(p.phi(j)),'SampleTime','p.dt');
            mult=-.5;
            if strcmp(event,'phaseU'), mult=-double(j==1); end
            gain=block('simulink/Math Operations/Gain',sprintf('Dip%d',j),'Gain',num(mult));
            link(pulse,gain,1)
            one=block('simulink/Sources/Constant',sprintf('One%d',j),'Value','1');
            amp=combine('simulink/Math Operations/Sum',sprintf('Scale%d',j),one,gain);
            wave=combine('simulink/Math Operations/Product',sprintf('Actual%d',j),src,amp);
            link(wave,h,1);
        end
end
inhibit=[];
if withTrip || any(strcmp(event,{'off','isolate','trip','ovp','acTrip','absorb'}))
    if withTrip || any(strcmp(event,{'trip','ovp','acTrip','absorb'}))
        if strcmp(event,'trip')
            chan={'IU','IV','IW'}; chan=chan(1:n); threshold=15; td=2e-6;
        elseif withTrip || any(strcmp(event,{'acTrip','absorb'}))
            chan={'UV','VW','WU'}; chan=chan(1:1+2*(n==3));
            threshold=1.25*sqrt(2)*Vac; td=2e-6;
            if withTrip, threshold=study.Threshold_V; td=study.Delay_us*1e-6; end
        else
            chan={'Vdc'}; threshold=110; td=20e-6;
            % Optional P2 rectifier test. Keep legacy event reports reproducible.
            if nargin>=6 && ~isempty(study) && strcmp(event,'ovp')
                threshold=study.BusTrip_V; td=study.BusDelay_us*1e-6;
                assert(isscalar(threshold) && isfinite(threshold) && threshold>Vset)
                assert(isscalar(td) && isfinite(td) && td>=dt)
            end
        end
        for j=1:numel(chan)
            input=block('simulink/Signal Routing/From',['Sense' chan{j}],'GotoTag',chan{j});
            ab=block('simulink/Math Operations/Abs',['Magnitude' chan{j}]); link(input,ab,1)
            if j==1, val=ab;
            else, val=combine('simulink/Math Operations/MinMax',sprintf('Max%d',j),val,ab,'Function','max','Inputs','2'); end
        end
        flag=block('simulink/Logic and Bit Operations/Compare To Constant','Trip threshold',...
            'relop','>=','const',num(threshold)); link(val,flag,1)
        cmp=block('simulink/Signal Attributes/Data Type Conversion','Flag','OutDataTypeStr','double');
        link(flag,cmp,1)
        if withTrip && study.BusTrip_V>0
            % Independent DC detector. Total DC latency 20 us including the
            % downstream latch/output delay common to both protection paths.
            bus=block('simulink/Signal Routing/From','DC overvoltage input','GotoTag','Vdc');
            ov=block('simulink/Logic and Bit Operations/Compare To Constant','DC threshold',...
                'relop','>=','const',num(study.BusTrip_V)); link(bus,ov,1)
            dcFlag=block('simulink/Signal Attributes/Data Type Conversion','DC flag','OutDataTypeStr','double');
            link(ov,dcFlag,1)
            dcWait=block('simulink/Discrete/Delay','DC detection delay',...
                'DelayLength',num(round((20e-6-td)/dt)),'SampleTime','p.dt','InitialCondition','0');
            link(dcFlag,dcWait,1)
            cmp=combine('simulink/Math Operations/MinMax','Either fault',cmp,dcWait,'Function','max','Inputs','2');
        end
        latch=block('simulink/Discrete/Unit Delay','Latched','SampleTime','p.dt');
        det=combine('simulink/Math Operations/MinMax','Hold trip',cmp,latch,'Function','max','Inputs','2');link(det,latch,1)
        inhibit=block('simulink/Discrete/Delay','Total latency','DelayLength',num(round(td/dt)),...
            'SampleTime','p.dt','InitialCondition','0'); link(det,inhibit,1)
    else
        inhibit=pulse;
    end
    one=block('simulink/Sources/Constant','Allowed','Value','1');
    allow=combine('simulink/Math Operations/Sum','Enable',one,inhibit,'Inputs','+-');
    intercept('to_Gates',allow);
    if (withTrip && study.StopDC) || any(strcmp(event,{'isolate','trip','acTrip','absorb'}))
        intercept('to_Idc',allow)
    end
    if strcmp(event,'absorb')
        % Hypothetical matched resistive sink, latched on, absent from P1.
        % Single across UV, or a floating delta equivalent to the original Y.
        phases='UVW';
        for j=1:1+2*(n==3)
            a=get_param([m '/I_' phases(j)],'PortHandles');
            b=get_param([m '/I_' phases(mod(j,n)+1)],'PortHandles');
            shunt(a.LConn(1),b.LConn(1),p.Rload*(1+2*(n==3)),inhibit,10+j)
        end
    end
end
if isDump, addDump27ac(m,p,study,nr,inhibit); end
out=sim(m); X=out.traces;
assert(size(X,1)==nr && all(isfinite(X(:))) && mean(diff(X(:,1))==0)<.01)
[r,d]=eventMetrics27ac(p,X,event,pre,duration,t0);
if isDump, [r,d]=dumpMetrics27ac(study,p,out,pre,r,d); end
    function h=block(src,nm,varargin)
        h=add_block(src,[m '/' nm],varargin{:},'Position',[80 y 180 y+30]); y=y+55;
    end
    function connect(a,b)
        add_line(m,a,b,'autorouting','off');
    end
    function link(h1,h2,ix)
        from=get_param(h1,'PortHandles'); to=get_param(h2,'PortHandles');
        connect(from.Outport(1),to.Inport(ix));
    end
    function h=combine(src,nm,a1,b1,varargin)
        h=block(src,nm,varargin{:}); link(a1,h,1);link(b1,h,2)
    end
    function intercept(target,allowSignal)
        tg=get_param([m '/' target],'PortHandles');
        wire=get_param(tg.Inport,'Line'); prior=get_param(wire,'SrcPortHandle');
        delete_line(wire);
        gate=block('simulink/Math Operations/Product',['Mask_' target]);
        ph=get_param(gate,'PortHandles');connect(prior,ph.Inport(1));
        link(allowSignal,gate,2); connect(ph.Outport(1),tg.Inport);
    end
    function shunt(a1,b1,res,signal,index)
        % Switch on resistance represents the entire switched load.
        sw=block('spsIdealSwitchLib/Ideal Switch',sprintf('Switched R%d',index),...
            'Ron',num(res),'Rs','1e8','Cs','inf','Measurements','off');
        pins=get_param(sw,'PortHandles');
        connect(a1,pins.LConn(1));connect(b1,pins.RConn(1));link(signal,sw,1)
    end
end
function txt=num(v)
txt=sprintf('%.16g',v);
end
function discard(m,f,folder)
if bdIsLoaded(m), close_system(m,0); end
if isfile(f), delete(f); end
if isfolder(folder) && numel(dir(folder))<=2, rmdir(folder); end
end
