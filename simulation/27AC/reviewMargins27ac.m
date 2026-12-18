function [source,logic,margin] = reviewMargins27ac(roundNo,outputDir)
% Analytical pressure tests for P2. Does not drive any external equipment.
% Lumped lossless wiring inductance + 50 mOhm source feeding uncharged C400.
% Downstream switch assumed open. No TVS or current limiting in this bound.
if nargin<2,outputDir='';end
assert(ismember(roundNo,0:3))
C=1e-6; R=.05; Vin=85;
rows=[];
for L=[1 2 5 10]*1e-6
    a=R/(2*L); w=sqrt(1/(L*C)-a^2);
    % Integral of the unit-step response for a finite ramp.
    t=(0:10e-9:500e-6)';
    g=@(x) x-imag((1i+a/w)*expm1((-a+1i*w)*x)/(-a+1i*w));
    for tr=[0 100e-6 1e-3]
        if tr==0
            v=Vin*(1-exp(-a*t).*(cos(w*t)+a/w*sin(w*t)));
        else
            tt=[t;t+tr];
            v=Vin/tr*(g(tt)-g(max(0,tt-tr)));
        end
        rows=[rows;roundNo L*1e6 tr*1e6 max(v)]; %#ok<AGROW>
    end
end
source=array2table(rows,'VariableNames',{'Round','Wire_uH','Ramp_us','J6peak_V'});
assert(all(source.J6peak_V(source.Ramp_us==0)>150))
assert(all(source.J6peak_V(source.Ramp_us>0)<87))
% Illustrative auxiliary survival. Input domains collapse separately.
% Delay is illustrative. RUN sampled before the fault. SHOT follows trip.
modes=["INV1","INV3","PFC","AFE"];
causes=["lineOV","dcOV","auxUV","lost5P","lostJ8","lostJ10","lost12F","reset5V","beforeRun"];
k=0;
for mode=modes
    inv=startsWith(mode,"INV");
    for cause=causes
        armed=cause~="beforeRun";
        rst=cause~="reset5V";
        floating=cause~="lost12F";
        valid=~any(cause==["auxUV","lost5P","lostJ8","lostJ10"]);
        rectIgnored=cause=="lost12F" || (roundNo==0 && any(cause==["lineOV","lostJ8"]));
        trip=armed && (inv || ~rectIgnored);
        seen=armed && inv && rst;
        if roundNo==0, seen=seen && valid && floating; end
        allow=seen && floating && rst;
        shot=allow && trip;
        k=k+1;
        cases(k)=struct('Round',roundNo,'Mode',mode,'Cause',cause,... %#ok<AGROW>
            'WasRunning',armed,'RequestRemoved',trip,'DumpAvailable',shot,...
            'ConditionalWidth_us',350*double(shot));
        assert(~shot || (armed && inv && rst && floating))
    end
end
logic=struct2table(cases);
% A common-mode step into two mismatched 22 pF branches (no PCB parasitics).
rt=99800/100.8; rows=[];
for bus=[12 24 85]
    for tol=[.05 .01 .005]
        tau=22e-12*rt*[1-tol 1+tol];
        tp=log(tau(2)/tau(1))/(1/tau(1)-1/tau(2));
        glitch=bus/100.8*(exp(-tp/tau(2))-exp(-tp/tau(1)));
        headroom=(9.72531258-sqrt(2)*6)/100.8;
        rows=[rows;roundNo bus 100*tol tp*1e9 glitch*1e3 headroom*1e3 (headroom-glitch-.006)*1e3]; %#ok<AGROW>
    end
end
margin=array2table(rows,'VariableNames',{'Round','CommonStep_V','Ctol_pct','tpk_ns','Transient_mV','Headroom6_mV','After6mV_mV'});
if strlength(string(outputDir))
    writetable(source,fullfile(outputDir,'inrush.csv'));
    writetable(logic,fullfile(outputDir,'permit.csv'));
    writetable(margin,fullfile(outputDir,'cm.csv'));
end
end
