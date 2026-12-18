function saveDump27ac(T,waves,outdir)
% Cross-check the case list, physical measurements and time-step convergence.
c=dumpCases27ac; cols=fieldnames(c);
assert(height(T)==numel(c) && numel(c)==numel(waves));
for j=1:height(T)
    r=waves{j}.caseInfo;
    for i=1:numel(cols)
        f=cols{i}; assert(isequal(r.(f),c(j).(f)) && isequal(T.(f)(j),c(j).(f)),...
            'Incorrect setting for %s in case %d',f,j)
    end
    assert(T.LinePk_V(j)==r.LinePk_V && all(isfinite(waves{j}.fast(:))))
    if T.LinePk_ms(j)<.599
        assert(abs(max(abs(waves{j}.volts),[],'all')-r.LinePk_V)<1e-3)
    end
    if isfinite(r.Cut_us)
        delay=r.Delay_us; if r.BusTrip_V>0, delay=20; end
        assert(abs(r.Cut_us-r.Detect_us-delay)<1e-5)
    end
end
assert(all(abs(T.Pre_W-200)<2 & abs(T.PreUV_V-T.Vac_V)<.2))
assert(all(T.PrePeak_V(T.Trip)<T.Threshold_V(T.Trip)))
assert(all(isfinite(T.LinePk_V)) && all(T.Esum_mJ>=0))
assert(abs(T.LinePk_V(1)-238.31)<.2 && abs(T.LinePk_V(2)-152.36)<.2)
assert(all(isfinite(T.Cut_us(61:72))) && all(T.tvs_mJ(67:72)==0))
assert(all(T.LinePk_V(67:72)<T.LinePk_V(61:66)))
assert(all(T.sink_mJ(61:72)>0) && all(T.BranchPk_A(61:72)>1))
assert(all(T.BusMax_V(T.Group=="sourceOn")>T.BusMax_V(T.Group=="long")+5))
assert(all(T.tvs_mJ(T.Group=="openSink")>0))
off=T.Group=="dcGuard" & T.BusTrip_V==0; on=T.BusTrip_V>0;
assert(all(isnan(T.Cut_us(off))) && all(T.BusMax_V(off)>100))
assert(all(isfinite(T.Cut_us(on))) && all(T.BusMax_V(on)>=95 & T.BusMax_V(on)<96))
ref=[3 4 5 9 10 11 67 69 70 72]; fine=[46 47 48 58 59 60 77 87 97 107];
assert(all(T.Step_ns(ref)==50 & T.Step_ns(fine)==25))
vars={'LinePk_V','BranchPk_A','Esum_mJ'};
delta=max(abs(T{ref,vars}-T{fine,vars}),[],1);
fprintf('Maximum 50/25 ns changes: %.4f V / %.4f A / %.4f mJ\n',delta)
assert(all(delta<[.5 .3 .5]))
T=T(:,[cols;setdiff(T.Properties.VariableNames',cols,'stable')]);
% Remove unused fields from the generic overload and recovery tests.
T=removevars(T,{'Event','Duration_ms','Over120_ms','Over15_ms','End_W','Recover_ms','After60I_A'});
plotDump27ac(T,waves,outdir);
writetable(T,fullfile(outdir,'dump.csv'));
save(fullfile(outdir,'dump.mat'),'T','waves')
end
