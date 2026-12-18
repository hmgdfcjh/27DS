function [T,data]=run27ac(variant,outdir)
% RUN27AC   Simulate the four P1 circuits and export measured data.
% run27ac()          12 rated tests at 24, 36 and 48 Vrms
% run27ac('fine')    four 25 ns validation runs
% run27ac('lowLC')   eight reduced inductance and capacitance tests
if nargin<1, variant='rated'; end
if nargin<2, outdir=fullfile(fileparts(mfilename('fullpath')),'results'); end
if ~isfolder(outdir), mkdir(outdir); end
switch variant
    case 'rated', tests=[repelem((1:4)',3),repmat([24;36;48],4,1)];
    case 'fine',  tests=[1 24;2 48;3 24;4 48];
    case 'lowLC', tests=[repelem((1:4)',2),repmat([24;48],4,1)];
    otherwise, error('Choose rated, fine or lowLC.')
end
data=cell(size(tests,1),1); rows=cell(size(data));
for k=1:size(tests,1)
    [rows{k},data{k}]=case27ac(tests(k,1),tests(k,2),variant);
end
T=struct2table(vertcat(rows{:}));
writetable(T,fullfile(outdir,[variant '.csv']))
if strcmp(variant,'rated')
    save(fullfile(outdir,'waveforms.mat'),'data','T')
    plot27ac(data,T,outdir)
end
disp(T(:,{'Mode','Vac_V','Pout_W','Vdc_V','VdcPP_V','Ipk_A','PF','THD_pct'}))
end
