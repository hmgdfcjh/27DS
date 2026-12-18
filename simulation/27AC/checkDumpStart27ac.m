function T=checkDumpStart27ac
% Isolate the unprotected 3-phase initial transient before arming any load test.
% Use a separate diagram so an open model or any unsaved edits remain intact.
folder=tempname; mkdir(folder);
[~,key]=fileparts(folder); m=['start' key]; file=fullfile(folder,[m '.slx']);
copyfile(fullfile(fileparts(mfilename('fullpath')),'ac27_inv3.slx'),file)
guard=onCleanup(@()discard(m,file,folder));
load_system(file); ws=get_param(m,'ModelWorkspace');
rows=zeros(6,5); j=0;
for v=[24 36 48]
    for ramp=[0 .002]
        p=config27ac(2,v); p.Vdc=100; p.dumpRamp=ramp;
        p.P0=p.P+p.n*(p.DCR+p.Ron)*p.Irms^2+p.Vdc^2/p.Rbleed;
        ws.assignin('p',p);
        out=sim(m,'StopTime','0.012');
        [pk,k]=max(max(abs(out.traces(:,5:7)),[],2));
        j=j+1; rows(j,:)=[v ramp*1e3 pk (k-1)*p.dt*1e6 1.15*sqrt(2)*v];
    end
end
T=array2table(rows,'VariableNames',{'Vac_V','Ramp_ms','Peak_V','At_us','FastThreshold_V'});
assert(T.Peak_V(5)>1.25*sqrt(2)*48 && all(T.Peak_V(2:2:end)<T.FastThreshold_V(2:2:end)))
end
function discard(m,f,folder)
if bdIsLoaded(m), close_system(m,0); end
if isfile(f), delete(f); end
if isfolder(folder) && numel(dir(folder))<=2, rmdir(folder); end
end
