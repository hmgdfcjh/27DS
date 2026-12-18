function delta=verify27ac(outdir)
% Offline numerical regression checks for the three completed sweeps.
% Tolerances here are simulation sanity checks, not hardware specifications.
if nargin<1, outdir=fullfile(fileparts(mfilename('fullpath')),'results'); end
A=readtable(fullfile(outdir,'rated.csv'));
B=readtable(fullfile(outdir,'fine.csv'));
C=readtable(fullfile(outdir,'lowLC.csv'));
assert(isequal(A.Mode,repelem((1:4)',3)) && isequal(A.Vac_V,repmat([24;36;48],4,1)))
assert(isequal(B.Mode,(1:4)') && isequal(B.Vac_V,[24;48;24;48]))
assert(isequal(C.Mode,repelem((1:4)',2)) && isequal(C.Vac_V,repmat([24;48],4,1)))
T=[A;B;C]; rect=T.Mode>=3; inv=~rect;
assert(all(abs(T.Pout_W-200)<1 & abs(T.UV_V-T.Vac_V)<0.1 & abs(T.Vdc_V-85)<0.1))
assert(all(T.Pin_W>T.Pout_W & abs(T.Residual_W)<0.1 & abs(T.Dead_ns-100)<1e-6))
assert(all(T.VdcMax_V<100 & T.DCdrift_V<0.02 & T.CycleDelta_W<0.1))
assert(all(T.PF(rect)>.99 & T.PF(rect)<=1 & isnan(T.VacSwPP_V(rect))))
assert(all(T.ILswPP_A<1 & T.VdcLFPP_V<4.25) && all(T.VacSwPP_V(inv)<.5))
assert(all(abs(T.BusCapRms_A-T.BusCapDiff_A)./T.BusCapRms_A<.02))
s=load(fullfile(outdir,'waveforms.mat'));
assert(numel(s.data)==12 && max(abs(s.T{:,:}-A{:,:}),[],'all','omitnan')<1e-8)
for j=1:12
    d=s.data{j}; assert(d.mode==A.Mode(j) && d.Vac==A.Vac_V(j));
    assert(numel(d.t)==10000 && numel(d.zoom.t)==2000)
end
a=A([1 6 7 12],:);
fields={'Pout_W','Vdc_V','VdcPP_V','Ipk_A','ILswPP_A','VacSwPP_V','BusCapRms_A','THD_pct'};
err=abs(a{:,fields}-B{:,fields});
delta=array2table(err,'VariableNames',fields,'RowNames',{'INV1_24','INV3_48','PFC1_24','AFE3_48'});
assert(all(max(err,[],1,'omitnan')<[.2 .05 .05 .05 .02 .02 .05 .1]))
fprintf('Verified %d cases. Absolute changes from 50 ns to 25 ns\n',height(T)); disp(delta)
end
