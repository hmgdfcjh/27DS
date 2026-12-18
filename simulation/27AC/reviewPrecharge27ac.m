function T = reviewPrecharge27ac(roundNo, outputDir)
% R2/R3 U41 static limits. J6 and J1 ladder mismatch + TLV3202 offset.
% Offset at the data-sheet test condition is a stress assumption, not a
% bound on transient behaviour at other common modes. No MOSFET SOA model.
if nargin<2,outputDir='';end
assert(ismember(roundNo,[2 3]))
% Nominal reference, shunts, Thevenin source and resistive bridge.
% U41 compares a source node biased to GND with the bus node biased to
% VREF, and the other channel checks the opposite polarity.
bits=dec2bin(0:1023,10)-'0'; s=2*bits-1;
vt=2.5*(1+.002*s(:,1));
r1=99800*(1+.001*s(:,2)); r2=2700*(1+.001*s(:,3));
r3=99800*(1+.001*s(:,4)); r4=2700*(1+.001*s(:,5));
a=1e5*(1+.01*s(:,6)); b=1e7*(1+.01*s(:,7));
c=1e5*(1+.01*s(:,8)); d=1e7*(1+.01*s(:,9));
vos=.006*s(:,10);
% Worst signed limits sampled at the corners. Include the load of the
% opposite (nominal) pair of bias arms. Use identical conventions in both
% directions, taking the lower of J1 and J6 as the independent variable.
sz=0;
for v=[12 24 36 48 60 72 85]
    gHI=1./r1+1./r2+1./(a+b)+1/10.1e6;
    gLO=1./r3+1./r4+1./(c+d)+1/10.1e6;
    vLo=(v./r3+vt./(c+d))./gLO;
    cmpLo=(vLo.*d+vt.*c)./(c+d);
    vHi=(cmpLo+vos).*(a+b)./b;
    trip=(vHi.*gHI-vt/10.1e6).*r1-v;
    nominal=.025*(1+(99800/2700)+2*99800/10.1e6);
    sz=sz+1;
    tab(sz)=struct('Round',roundNo,'Nominal_V',v,'MatchTrip_V',nominal,...
        'SampleMin_V',min(trip),'SampleMax_V',max(trip),...
        'Points',numel(trip),'Pass100mV',all(trip>.10),...
        'Block2V',all(trip<2)); %#ok<AGROW>
end
T=struct2table(tab);
assert(all(T.Block2V))
if strlength(string(outputDir))
    writetable(T,fullfile(outputDir,'match.csv'))
    % Independent interlock still required. Short circuit estimation is
    % conditional on the assumed lumped resistance, NOT a current guarantee.
    delta=[.1 .2 .95 2 20]'; Rpath=.058;
    pres=table(delta,delta/Rpath,.5*2723e-6*delta.^2,...
        'VariableNames',{'Delta_V','OhmicEstimate_A','EqualizingLoss_J'});
    writetable(pres,fullfile(outputDir,'equalize.csv'))
    if roundNo==3
        writetable(stepResponse(nominal),fullfile(outputDir,'delta_step.csv'))
    end
end
end

function sweep=stepResponse(nominal)
% Small-signal differences x=SRAW-SDC and y=SA_L-SB_H (shifted by bias).
% Both bias amplifier arms vary identically for nominal components.
% C426 and C457 each go to PV-. C458 and C459 span comparator inputs.
% Gives ideal first threshold crossing only. External precharge must be
% stable before PRE_OK. Separate current and hard shutdown paths required.
r=99800; a=1e5; b=1e7; g=1/r+1/2700;
G=[g+2/a -2/a;-1/a 1/a+1/b];
u=G\[1/r;0];
target=2.5*a/(a+b); assert(abs(nominal-target/u(2))<1e-6)
s=0;
for cd=[100 1000]
    A=diag([100 2*cd]*1e-12)\G;
    for delta=[.1 1 2 4 20]
        t=NaN;
        if delta>nominal
            err=@(sec) delta*([0 1]*(eye(2)-expm(-A*sec))*u)-target;
            t=fzero(err,[0 .005]);
        end
        s=s+1;
        rows(s)=struct('Cap_pF',cd,'Step_V',delta,'SlowPole_us',... %#ok<AGROW>
            1e6/min(eig(A)),'Detect_us',t*1e6);
    end
end
sweep=struct2table(rows);
end
