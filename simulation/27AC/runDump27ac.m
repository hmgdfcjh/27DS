function [T,waves]=runDump27ac(ids,outdir)
% Example: [T,d]=runDump27ac(1:6); runDump27ac() for the complete report.
% With an explicit folder only, write separate MAT files for batch workers.
c=dumpCases27ac; allRows=nargin==0 || isempty(ids);
if allRows, ids=1:numel(c); end
perCase=nargin>=2;
if ~perCase, outdir=fullfile(fileparts(mfilename('fullpath')),'results'); end
if ~isfolder(outdir), mkdir(outdir); end
rows=cell(numel(ids),1); waves=cell(size(rows));
for j=1:numel(ids)
    s=c(ids(j)); fprintf('ID %d / %d   %s   %s\n',s.ID,numel(c),s.Group,s.Scheme);
    [r,d]=event27ac(s.Mode,s.Vac_V,'dump',s.Step_ns/1e9,s.Set_V,s);
    rows{j}=r; waves{j}=d;
    if perCase, save(fullfile(outdir,sprintf('dump%03d.mat',s.ID)),'r','d'); end
end
T=struct2table(vertcat(rows{:}));
if allRows && ~perCase
    saveDump27ac(T,waves,outdir);
    writetable(checkDumpStart27ac(),fullfile(outdir,'dump_start.csv'));
end
end
