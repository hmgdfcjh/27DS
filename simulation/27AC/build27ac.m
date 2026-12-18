function model = build27ac(mode,folder)
% Rebuild Schematic1 / P1 as a discrete Specialized Power Systems circuit.
% Write into folder. Existing open diagrams are never closed here.
if nargin<2, folder=fileparts(mfilename('fullpath')); end
p=config27ac(mode,24); model=p.name; n=p.n;
assert(~bdIsLoaded(model),'Close the existing %s diagram before rebuilding.',model)
load_system('simulink'); new_system(model);
ws=get_param(model,'ModelWorkspace'); ws.assignin('p',p);
set_param(model,'SolverType','Fixed-step','Solver','FixedStepDiscrete',...
    'FixedStep','p.dt','StopTime','p.stop','SaveOutput','off','SaveTime','off',...
    'SignalLogging','off','ReturnWorkspaceOutputs','on','EnableMultiTasking','off',...
    'ZoomFactor','FitSystem');
titles={'单相逆变   /   SPWM','三相逆变   /   SVPWM','单相 PFC   /   PWM 整流','三相有源整流   /   SVPWM'};
links={'J3 接通，J4、J5 断开，W 停用','J3、J4、J5 接通，三线制浮星负载',...
    'J3、J4、J5 断开，W 停用','J3、J4、J5 断开，三线制交流源'};
note(35,15,['27AC     |     ' titles{mode}],18,'[0.05 0.21 0.34]');
note(35,55,['P1     •     200 W     /     50 kHz     /     50 Hz          ' links{mode}],11,'[0.05 0.38 0.39]');
sps('powergui','powergui',[1030 20 1150 70],'SimulationMode','Discrete',...
    'SampleTime','p.dt','SolverType','Tustin/Backward Euler (TBE)');
note(35,108,'01    J2   交流端与滤波',12,'[0.05 0.38 0.39]');
note(485,108,'02    SW_U / V / W   与桥臂',12,'[0.05 0.38 0.39]');
note(890,108,'03    J1   直流母线',12,'[0.05 0.38 0.39]');
% Bridge A/B/C from top to bottom, DC+ and PV- on the right.
bridge=sps('Universal Bridge','IRFB4227   Q1-Q6',[705 170 830 530],...
    'Device','MOSFET / Diodes','Arms',num2str(n),'Ron','p.Ron',...
    'SnubberResistance','1e7','SnubberCapacitance','inf');
if n==2, set_param(bridge,'Name','IRFB4227   Q1-Q4'); end
h=get_param(bridge,'PortHandles'); ac=h.LConn;
for j=1:n
    xy=get_param(ac(j),'Position'); y(j)=xy(2); %#ok<AGROW>
end
ph='UVW'; tags={'UV','VW','WU'}; nv=1+2*(n==3);
for j=1:n
    rl=sps('Series RLC Branch',sprintf('L%d  330 uH',j),[535 y(j)-15 635 y(j)+15],...
        'BranchType','RL','Resistance','p.DCR','Inductance','p.L');
    am=sps('Current Measurement',['I_' ph(j)],[425 y(j)-22 465 y(j)+7]);
    a(j)=pin(am,'L',1); %#ok<AGROW>
    wire(pin(am,'R',1),pin(rl,'L',1)); wire(pin(rl,'R',1),ac(j));
    tagout(am,1,['I' ph(j)],475,y(j)-54);
end
if ~p.rect
    note(35,149,'C5–C7    2.2 µF   ∥   100 kΩ    /    R6–R8',10,'[0.05 0.21 0.34]');
end
note(890,149,'C1–C4  +  C101 / 201 / 301',10,'[0.05 0.21 0.34]');
% Each jumper interrupts its complete parallel RC branch. No neutral return.
if n==2
    if p.rect
        b=sps('AC Voltage Source','AC   UV',[65 y(1)+15 105 y(2)-15],...
            'Orientation','up','Amplitude','sqrt(2)*p.Vac','Phase','0','Frequency','p.f','SampleTime','p.dt');
        wire(pin(b,'R',1),a(1)); wire(pin(b,'L',1),a(2));
    else
        b=sps('Series RLC Branch','Load   UV',[70 y(1)+12 100 y(2)-12],...
            'Orientation','down','BranchType','R','Resistance','p.Rload');
        wire(pin(b,'L',1),a(1)); wire(pin(b,'R',1),a(2));
    end
else
    for j=1:3
        if p.rect
            b=sps('AC Voltage Source',['AC   ' ph(j)],[70 y(j)-15 155 y(j)+15],...
              'Orientation','right','Amplitude','p.Vpk','Phase',sprintf('p.phi(%d)*180/pi',j),...
              'Frequency','p.f','SampleTime','p.dt');
        else
            b=sps('Series RLC Branch',['Load   ' ph(j)],[70 y(j)-15 155 y(j)+15],...
                'BranchType','R','Resistance','p.Rload');
        end
        wire(pin(b,'R',1),a(j));
        if j==1, star=pin(b,'L',1); else, wire(star,pin(b,'L',1)); end
    end
end
for j=1:nv
    k=mod(j,n)+1;
    if ~p.rect
        x=184+78*(j==3);
        b=sps('Parallel RLC Branch',sprintf('C%d  R%d',4+j,5+j),...
            [x min(y([j k]))+12 x+29 max(y([j k]))-12-90*(j==3)],'Orientation','down',...
            'ShowName','off','BranchType','RC','Resistance','p.Rac','Capacitance','p.Cac');
        note(x-25,y(min(j,k))+23,sprintf('C%d',4+j),10,'[0.05 0.21 0.34]');
        wire(pin(b,'L',1),a(min(j,k))); wire(pin(b,'R',1),a(max(j,k)));
    end
    ym=round((y(j)+y(k))/2);
    if j==3, ym=y(1)-65; end
    b=sps('Voltage Measurement',['V_' tags{j}],[320 ym-17 352 ym+17],'ShowName','off');
    wire(pin(b,'L',1),a(j)); wire(pin(b,'L',2),a(k));
    tagout(b,1,tags{j},367,ym);
end
% Equivalent DC bank includes C101, C201, C301 even with W disabled.
plus=h.RConn(1); minus=h.RConn(2);
c=sps('Parallel RLC Branch','2723 uF',[914 295 960 408],'ShowName','off','Orientation','down',...
    'BranchType','RC','Resistance','p.Rbleed','Capacitance','p.Cdc','Setx0','on','InitialVoltage','p.Vdc');
note(854,326,'2723 µF',10,'[0.05 0.21 0.34]');
wire(plus,pin(c,'L',1)); wire(minus,pin(c,'R',1));
vm=sps('Voltage Measurement','DC sense',[1000 180 1040 216],'ShowName','off');
wire(plus,pin(vm,'L',1)); wire(minus,pin(vm,'L',2)); tagout(vm,1,'Vdc',1060,198);
if p.rect
    b=sps('Series RLC Branch','DC load',[1060 305 1094 395],'Orientation','down',...
        'BranchType','R','Resistance','p.Rdc');
    wire(plus,pin(b,'L',1)); wire(minus,pin(b,'R',1));
else
    b=sps('Controlled Current Source','DC supply',[1060 305 1110 395],'Orientation','up','Initialize','off');
    wire(plus,pin(b,'R',1)); wire(minus,pin(b,'L',1));
    tagin('Idc',b,1,980,470);
end
g=sps('Ground','PV-',[903 500 933 530]); wire(minus,pin(g,'L',1));
tagin('Gates',bridge,1,590,198);
note(35,580,'04    控制与驱动     /     20 µs 更新     ·     100 ns 死区',12,'[0.05 0.38 0.39]');
note(887,580,'05    测量与记录',12,'[0.05 0.38 0.39]');
% Keep the discrete plant and carrier at dt, the controller at one PWM period.
is={'IU','IV','IW'}; is=is(1:n);
alltags=[{'Vdc'} is tags(1:nv)];
mux=blk('Signal Routing/Mux','Sensors',[130 645 135 815],'Inputs',num2str(n+2),'ShowName','off');
for j=1:n+1, tagin(alltags{j},mux,j,35,640+(j-1)*40); end
if p.rect
    z0=blk('Sources/Constant','No RMS trim',[35 826 80 854],'Value','0','ShowName','off');
    sig(z0,1,mux,n+2);
else
    sq=blk('Math Operations/Math Function','UV squared',[134 850 171 880],'Operator','square','ShowName','off');
    tagin('UV',sq,1,35,865);
    integ=blk('Discrete/Discrete-Time Integrator','RMS sense',[203 847 249 883],'SampleTime','p.dt','ShowName','off');
    sig(sq,1,integ,1); sig(integ,1,mux,n+2);
end
dly=blk('Discrete/Unit Delay','ADC',[165 707 205 745],'SampleTime','p.dt',...
    'InitialCondition','[p.Vdc zeros(1,p.n+1)]');
sig(mux,1,dly,1);
ctrl=blk('User-Defined Functions/Level-2 MATLAB S-Function','Control',[235 655 375 780],...
    'FunctionName','ctrl27ac','Parameters','p','BackgroundColor','lightBlue');
sig(dly,1,ctrl,1);
if p.rect
    z=blk('Sinks/Terminator','Unused',[415 750 435 770]); sig(ctrl,3,z,1);
else
    tagout(ctrl,3,'Idc',412,771);
end
cnt=blk('Sources/Repeating Sequence Stair','Timer',[440 815 505 855],'OutValues','0:p.N-1','tsamp','p.dt');
ops={'<=','>'};
for j=1:2
    yy=664+(j-1)*60;
    comp=blk('Logic and Bit Operations/Relational Operator',['Edge' num2str(j)],...
        [515 yy-16 555 yy+16],'Operator',ops{j},'ShowName','off');
    sig(ctrl,j,comp,1); sig(cnt,1,comp,2);
    if j==1, both=blk('Logic and Bit Operations/Logical Operator','Window',[590 677 635 711],...
            'Operator','AND','Inputs','2','ShowName','off'); end
    sig(comp,1,both,j)
end
mask=blk('Sources/Constant','Invert low',[571 766 649 802],'Value','logical(repmat([0 1],1,p.n))');
inv=blk('Logic and Bit Operations/Logical Operator','PH PL',[663 685 704 735],'Operator','XOR','Inputs','2');
sig(both,1,inv,1); sig(mask,1,inv,2);
cv=blk('Signal Attributes/Data Type Conversion','UCC21520',[730 693 779 727],'OutDataTypeStr','double');
sig(inv,1,cv,1); tagout(cv,1,'Gates',799,710);
% Record final two periods without logging millions of unused startup samples.
if ~p.rect, alltags{end+1}='Idc'; end
z=blk('Signal Routing/Mux','Channels',[984 633 989 871],'Inputs',num2str(numel(alltags)+1),'ShowName','off');
for j=1:numel(alltags)+1
    names=[alltags {'Gates'}];
    tagin(names{j},z,j,890,640+(j-1)*28);
end
log=blk('Sinks/To Workspace','Record',[1030 726 1140 766],'VariableName','traces',...
    'SaveFormat','Array','MaxDataPoints','round(2/(p.f*p.dt))+1');
sig(z,1,log,1);
scope=blk('Sinks/Scope','Scope',[1120 805 1180 865],'NumInputPorts','3','LayoutDimensionsString','[3 1]',...
    'TimeSpan','0.04','DataLoggingLimitDataPoints','on','DataLoggingMaxPoints','40001',...
    'DataLoggingDecimateData','on','DataLoggingDecimation','20','AxesScaling','Auto');
% Keep a separate set of From tags so the Scope does not cross the logger.
for j=1:3
    ix=[2+n 2 1];
    tagin(alltags{ix(j)},scope,j,1030,805+30*(j-1));
end
note(35,900,'Scope    UV [V]    /    I_U [A]   (AC → bridge)    /    DC [V]         •         config27ac.m    +    ctrl27ac.m    +    run27ac.m',10,'[0.05 0.21 0.34]');
set_param(model,'ZoomFactor','FitSystem');
save_system(model,fullfile(folder,[model '.slx']));
close_system(model,0);

    function h=sps(kind,name,pos,varargin)
        lib=['sps' strrep(kind,' ','') 'Lib'];
        h=add_block([lib '/' kind],[model '/' name],varargin{:},'Position',pos,'FontSize',10);
    end
    function h=blk(kind,name,pos,varargin)
        h=add_block(['simulink/' kind],[model '/' name],varargin{:},'Position',pos,'FontSize',10);
    end
    function v=pin(h,type,ix)
        phs=get_param(h,'PortHandles');
        switch type
            case 'L', v=phs.LConn(ix);
            case 'R', v=phs.RConn(ix);
            case 'I', v=phs.Inport(ix);
            case 'O', v=phs.Outport(ix);
        end
    end
    function wire(x1,x2)
        add_line(model,x1,x2,'autorouting','on');
    end
    function sig(src,k1,dest,k2)
        wire(pin(src,'O',k1),pin(dest,'I',k2));
    end
    function tagout(src,k1,tag,x0,y0)
        t=blk('Signal Routing/Goto',['to_' tag],[x0 y0-11 x0+60 y0+11],'GotoTag',tag,'ShowName','off');
        sig(src,k1,t,1);
    end
    function tagin(tag,dest,k2,x0,y0)
        t=blk('Signal Routing/From',['from_' tag '_' get_param(dest,'Name')],[x0 y0-11 x0+60 y0+11],...
            'GotoTag',tag,'ShowName','off');
        sig(t,1,dest,k2);
    end
    function note(x0,y0,msg,sz,col)
        an=Simulink.Annotation(model,msg); an.FontSize=sz; an.FontName='Microsoft YaHei';
        an.ForegroundColor=col; an.HorizontalAlignment='left'; an.Position=[x0 y0];
    end
end
