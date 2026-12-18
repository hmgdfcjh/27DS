function T=checkProtection27ac(ids)
% Independent preliminary test of the proposed external protection circuit.
% All timing is lumped. No claim to simulate comparator or device parasitics.
if nargin==0, ids=1:20; end
c=dumpCases27ac; base=[67:72 67 69 67 69 67 69 67 69 70 72 67 69 138 140];
rows=cell(numel(ids),1);
for j=1:numel(ids)
    id=ids(j); s=c(base(id)); s.ID=id;
    s.Set_V=85; s.Sink_Ohm=5; s.Switch_Ohm=.032;
    s.Diode_V=1.0; s.Pulse_us=350; s.Group="nominal";
    % 10k + 4 x 1.58k + 3.92k ladder with 10 MOhm fail-low pull-down.
    b=1.58*(s.Vac_V/12); up=10.24-b;
    s.Threshold_V=99.8*2.5*b/(10+b+up*(1+(10+b)/1e4));
    switch id
        case {7,8}
            s.Delay_us=2; s.Group="slow2";
        case {9,10}
            s.Delay_us=20; s.Group="slow20";
        case {11,12}
            s.Group="highR"; s.Threshold_V=s.Threshold_V+1.5;
            s.Sink_Ohm=5.25; s.Diode_V=1.4; s.Path_uH=2; s.Delay_us=2;
        case {13,14,15,16}
            s.Group="fine"; s.Step_ns=25;
        case {17,18}
            s.Group="lowR"; s.Sink_Ohm=4.75; s.Diode_V=.7;
        case {19,20}
            s.Group="busGuard"; s.BusTrip_V=2.5*(1+99.8/2.70);
    end
    [r,~]=event27ac(s.Mode,s.Vac_V,'dump',s.Step_ns*1e-9,s.Set_V,s);
    assert(isfinite(r.Cut_us) && r.Open_A<.1 && r.AfterPulse_V<5)
    % Delay_us refers to the AC comparator path. The two DC tests use a
    % separate 20 us path. Report the detector which actually tripped.
    r.TripDelay_us=r.Cut_us-r.Detect_us;
    rows{j}=r;
end
T=struct2table(vertcat(rows{:}));
T=T(:,{'ID','Group','Mode','Vac_V','Set_V','Pre_W','Threshold_V','Step_ns',...
    'Delay_us','Pulse_us','Sink_Ohm','Diode_V','Switch_Ohm','Path_uH','Cut_us',...
    'LinePk_V','BusMax_V','sink_A','sink_W','sink_mJ','tvs_mJ','Open_A','AfterPulse_V',...
    'BusTrip_V','TripDelay_us'});
if isequal(ids,1:20)
    assert(max(abs(T.LinePk_V([1 3 4 6])-T.LinePk_V(13:16)))<.5)
    assert(all(abs(T.TripDelay_us(19:20)-20)<1e-5) && all(T.BusMax_V(19:20)<95.5))
    writetable(T,fullfile(fileparts(mfilename('fullpath')),'results','protection.csv'))
end
end
