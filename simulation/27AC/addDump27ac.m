function addDump27ac(m,p,s,nr,inhibit)
% Extra SPS branches at J2. No connection to the test bench load command.
y=3300; tags={'UV','VW','WU'}; ph='UVW';
if s.Trip, record(inhibit,'cut'); end
shared=any(s.Scheme==["bridge" "backup"]);
if shared
    % Separate floating diode bridge. Never connected to the main DC bus.
    vf=.85; ron=.02; drive=inhibit;
    if isfield(s,'Pulse_us')
        % One finite gate pulse from the rising edge of the latched fault.
        % Only the extra resistor opens again. The main bridge stays inhibited.
        vf=s.Diode_V; ron=s.Switch_Ohm;
        wait=blk('simulink/Discrete/Delay','End of dump pulse',...
            'DelayLength',num(round(s.Pulse_us*1e-6/p.dt)),...
            'SampleTime','p.dt','InitialCondition','0');
        link(inhibit,wait);
        drive=blk('simulink/Math Operations/Sum','Pulse','Inputs','+-');
        link(inhibit,drive)
        w=get_param(wait,'PortHandles'); h=get_param(drive,'PortHandles');
        wire(w.Outport(1),h.Inport(2))
        record(drive,'pulseOn')
    end
    rect=blk('spsUniversalBridgeLib/Universal Bridge','J2 dump rectifier',...
        'Device','Diodes','Arms',num(p.n),'Ron','0.02','ForwardVoltage',num(vf),...
        'SnubberResistance','1e6','SnubberCapacitance','inf');
    pins=get_param(rect,'PortHandles');
    for k=1:p.n
        node=get_param([m '/I_' ph(k)],'PortHandles');
        wire(node.LConn(1),pins.LConn(k));
    end
    a.LConn=pins.RConn(1); b.LConn=pins.RConn(2);
    z=blk('spsIdealSwitchLib/Ideal Switch','Common switch',...
        'Ron',num(ron),'Rs','1e6','Cs','inf','Measurements','off');
    link(drive,z);
    series=blk('spsSeriesRLCBranchLib/Series RLC Branch','Pulse resistor and path',...
        'BranchType','RL','Resistance',num(s.Sink_Ohm),'Inductance',num(s.Path_uH*1e-6));
    wirepins=get_param(series,'PortHandles');
    wire(b.LConn,wirepins.RConn(1)); b.LConn=wirepins.LConn(1);
    branch(z,'sinkUV')
end
for j=1:1+2*(p.n==3)
    a=get_param([m '/I_' ph(j)],'PortHandles');
    b=get_param([m '/I_' ph(mod(j,p.n)+1)],'PortHandles');
    name=tags{j};
    if s.RC_uF>0
        z=blk('spsSeriesRLCBranchLib/Series RLC Branch',['Damp ' name],...
            'BranchType','RC','Resistance',num(s.RC_Ohm),'Capacitance',num(s.RC_uF*1e-6));
        branch(z,['rc' name]);
    end
    if s.Knee_V>0
        % 5KP75CA piecewise-linear approximation. Explicit one-step feedback.
        v=blk('simulink/Signal Routing/From',['TVS voltage ' name],'GotoTag',name);
        mem=blk('simulink/Discrete/Unit Delay',['TVS history ' name],'SampleTime','p.dt');
        dz=blk('simulink/Discontinuities/Dead Zone',['Breakdown ' name],...
            'LowerValue',num(-s.Knee_V),'UpperValue',num(s.Knee_V));
        g=blk('simulink/Math Operations/Gain',['TVS slope ' name],'Gain',num(1/s.Rd_Ohm));
        z=blk('spsControlledCurrentSourceLib/Controlled Current Source',['TVS ' name],...
            'Initialize','off');
        link(v,mem);link(mem,dz);link(dz,g);link(g,z);
        branch(z,['tvs' name]);
    end
    if s.Sink_Ohm>0 && ~shared
        assert(s.Trip)
        z=blk('spsIdealSwitchLib/Ideal Switch',['Dump ' name],...
            'Ron',num(s.Sink_Ohm),'Rs','1e8','Cs','inf','Measurements','off');
        link(inhibit,z);
        branch(z,['sink' name]);
    end
end
    function h=blk(src,nm,varargin)
        h=add_block(src,[m '/' nm],varargin{:},'Position',[80 y 180 y+30]); y=y+55;
    end
    function wire(u,v)
        add_line(m,u,v,'autorouting','off');
    end
    function link(src,dst)
        u=get_param(src,'PortHandles'); v=get_param(dst,'PortHandles');
        wire(u.Outport(1),v.Inport(1))
    end
    function record(src,nm)
        h=blk('simulink/Sinks/To Workspace',['Log ' nm],'SaveFormat','Array',...
            'VariableName',nm,'MaxDataPoints',num(nr));
        link(src,h)
    end
    function branch(src,nm)
        sense=blk('spsCurrentMeasurementLib/Current Measurement',['Current ' nm]);
        h=get_param(src,'PortHandles'); w=get_param(sense,'PortHandles');
        wire(a.LConn(1),w.LConn(1)); wire(w.RConn(1),h.LConn(1)); wire(h.RConn(1),b.LConn(1));
        record(sense,nm)
    end
end
function txt=num(v)
txt=sprintf('%.16g',v);
end
