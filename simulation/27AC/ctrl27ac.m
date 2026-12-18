function ctrl27ac(b)
% Level-2 MATLAB S-function. One update per carrier, no compiled MEX needed.
b.NumDialogPrms=1;
p=b.DialogPrm(1).Data;
b.NumInputPorts=1; b.NumOutputPorts=3;
b.InputPort(1).Dimensions=1+p.n+1; % Vdc, n currents towards bridge, integrated Vuv^2
b.InputPort(1).DirectFeedthrough=true;
b.InputPort(1).SamplingMode='Sample';
for j=1:3, b.OutputPort(j).SamplingMode='Sample'; end
b.OutputPort(1).Dimensions=2*p.n;
b.OutputPort(2).Dimensions=2*p.n;
b.OutputPort(3).Dimensions=1; % external inverter supply, amperes
b.SampleTimes=[p.T 0];
b.RegBlockMethod('PostPropagationSetup',@allocate);
b.RegBlockMethod('InitializeConditions',@init);
b.RegBlockMethod('Outputs',@outputs);
b.RegBlockMethod('Update',@update);
end
function allocate(b)
b.NumDworks=1;
b.Dwork(1).Name='reg';
b.Dwork(1).Dimensions=5+b.DialogPrm(1).Data.n;
b.Dwork(1).DatatypeID=0;
b.Dwork(1).Complexity='Real';
b.Dwork(1).UsedAsDiscState=true;
end
function init(b)
p=b.DialogPrm(1).Data;
b.Dwork(1).Data=[0;0;0;p.P0;1;zeros(p.n,1)];
end
function outputs(b)
[~,first,last,idc]=step(b);
b.OutputPort(1).Data=first;
b.OutputPort(2).Data=last;
b.OutputPort(3).Data=idc;
end
function update(b)
b.Dwork(1).Data=step(b);
end
function [s,first,last,idc]=step(b)
p=b.DialogPrm(1).Data; s=b.Dwork(1).Data; u=b.InputPort(1).Data;
% In component-tolerance runs the controller retains nominal LC estimates.
if isfield(p,'nominalLC'), p.L=p.nominalLC(1); p.Cac=p.nominalLC(2); end
k=round(b.CurrentTime*p.fs); w=2*pi*p.f;
theta=w*(k+0.5)*p.T+p.phi;
vbus=max(u(1),0.6*p.Vdc);
% Half-cycle mean suppresses double-line-frequency feedthrough to Iref.
s(1)=s(1)+vbus;
if mod(k+1,p.half)==0
    e=p.Vdc-s(1)/p.half;
    % The low-voltage study only: scale the power PI with nominal DC voltage.
    if isfield(p,'busGainScale'), e=e*p.busGainScale; end
    s(3)=clamp(s(3)+110*(p.half*p.T)*e,-60,60);
    s(4)=clamp(p.P0+10*e+s(3),0,1.45*p.P);
    if ~p.rect
        rmsUV=sqrt(max(0,u(end)-s(2))/(p.half*p.T));
        s(5)=clamp(s(5)+0.65*(1-rmsUV/p.Vac),0.9,1.1);
    end
    s(1)=0; s(2)=u(end);
end
idc=s(4)/p.Vdc;
ramp=1;
if isfield(p,'dumpRamp') && p.dumpRamp>0
    % Only for the load-rejection study: start with discharged AC filters.
    ramp=min(1,(k+.5)*p.T/p.dumpRamp);
    idc=idc*ramp^2;
end
r=p.DCR+p.Ron;
if p.rect
    % Ideal phase reference locked to the test source. Positive i flows to AC.
    Ipk=-sqrt(2)*p.Irms*s(4)/p.P;
    i=Ipk*sin(theta);
    err=Ipk*sin(theta-w*p.T/2)+u(2:p.n+1);
    v=p.Vpk*sin(theta)+r*i+p.L*w*Ipk*cos(theta)+0.3*p.L/p.T*err;
else
    % Resistive load and delta filter feed-forward, RMS trim every 10 ms.
    G=p.P/(p.n*p.Vpk^2/2)+p.n/p.Rac;
    B=p.n*w*p.Cac;
    vref=s(5)*p.Vpk*ramp;
    i=vref*(G*sin(theta)+B*cos(theta));
    di=w*vref*(G*cos(theta)-B*sin(theta));
    v=vref*sin(theta)+r*i+p.L*di;
end
% Dead-time compensation rolls off around each current zero.
d=v/vbus+(p.dead/p.N)*clamp(i/0.35,-1,1);
d=0.5+d-(max(d)+min(d))/2;
% Integer pulse widths, accumulated fractional error and centred edges.
ticks=clamp(d*p.N,2*p.dead+2,p.N-2*p.dead-2)+s(6:end);
width=round(ticks); s(6:end)=ticks-width;
a=floor((p.N-width+mod(k,2))/2); z=a+width;
% Comparator selects [first,last) for high and its complement for low.
first=reshape([a'+p.dead;a'],[],1);
last=reshape([z';z'+p.dead],[],1);
end
function x=clamp(x,lo,hi)
x=max(lo,min(hi,x));
end
