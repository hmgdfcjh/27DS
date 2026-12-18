function saveEvents27ac(T,waves,outdir)
% Validate the event sequence and export comparable results.
assert(isequal(T.ID,(1:50)') && numel(waves)==50)
% A final-cycle number requires a whole post-event cycle.
short=T.Observed_ms<20;
T.EndBusMean_V(short)=NaN; T.EndIpk_A(short)=NaN;
for k=find(short)'
    waves{k}.caseInfo.EndBusMean_V=NaN;
    waves{k}.caseInfo.EndIpk_A=NaN;
end
assert(all(abs(T.Pre_W-200)<2) && all(T.PreIpk_A<14))
assert(all(T.LinePk_V([1 5])>T.LinePk_V([17 22])))
assert(all(T.BusMax_V([4 8])>T.BusMax_V([19 24])+10))
assert(all(T.After60I_A([12 16])>.5))
assert(all(T.BusMin_V([47 48])<90))
assert(all(T.BusMax_V([29 32])<111 & T.BusMax_V([29 32])>=110))
for k=[21 26 37]
    assert(abs(T.GatesOff_ms(k)-T.Over15_ms(k)-.002)<.00011)
end
for k=[27 28 30 31]
    w=waves{k};
    z=w.fast(find(w.us>=1,1),4);
    assert(abs(z-.5*sqrt(2)*T.Vac_V(k))<.2,'AC sag not applied')
end
for k=[38 39 40 41 46]
    w=waves{k};
    p=find(w.fast(:,3)>=1.25*sqrt(2)*T.Vac_V(k),1);
    assert(abs(T.GatesOff_ms(k)*1000-w.us(p)-2)<.11)
end
ref=[1 5 20 21 39]; fine=[34 35 36 37 46];
assert(all(T.Step_ns(fine)==25))
err=abs(T{ref,{'BusMax_V','LinePk_V','Ipk_A'}}-T{fine,{'BusMax_V','LinePk_V','Ipk_A'}});
fprintf('25 ns vs 50 ns: peak deltas for DC voltage, line voltage, current\n')
disp(err);
assert(all(max(err,[],1)<[1 5 1]))
T=movevars(T,'ID','Before','Mode');
writetable(T,fullfile(outdir,'events.csv'));
save(fullfile(outdir,'events.mat'),'waves','T')
plotEvents27ac(waves,outdir)
end
