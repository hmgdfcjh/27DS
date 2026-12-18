function [r,d,raw]=case27ac(mode,Vac,variant)
% Run one case and close only a diagram opened by this function.
% [r,d,raw] = case27ac(3,24) returns full-rate samples for the last 40 ms.
if nargin<3, variant='rated'; end
switch variant
    case 'rated'
        p=config27ac(mode,Vac);
    case 'fine'
        p=config27ac(mode,Vac,25e-9);
    case 'lowLC'
        p=config27ac(mode,Vac);
        p.nominalLC=[p.L p.Cac]; % unchanged controller estimates
        p.L=270e-6; p.Cdc=4*680e-6*0.80+3*1e-6; p.Cac=2.2e-6*0.95;
    otherwise
        error('Choose rated, fine or lowLC.')
end
m=p.name; path=fullfile(fileparts(mfilename('fullpath')),[m '.slx']);
if ~bdIsLoaded(m)
    load_system(path);
    cleanup=onCleanup(@()close_system(m,0));
else
    assert(strcmpi(get_param(m,'FileName'),path) && strcmp(get_param(m,'Dirty'),'off'),...
       'Save your changes and close the other open copy of %s first.',m)
    ws=get_param(m,'ModelWorkspace'); previous=ws.getVariable('p');
    cleanup=onCleanup(@()restoreCase(m,previous));
end
% Set the actual model workspace BEFORE SPS initialization. On R2022a a
% SimulationInput override alone can leave powergui at its saved time step.
ws=get_param(m,'ModelWorkspace'); ws.assignin('p',p);
output=sim(m);
[r,d]=measure27ac(p,output.traces);
if nargout>2
    raw.p=p; raw.X=output.traces;
    raw.t=p.stop+p.dt*((1:size(raw.X,1))'-size(raw.X,1));
end
fprintf('%s   %s   %g V   %.3f W   Vdc %.4f V   Ipk %.3f A\n',...
    m,variant,Vac,r.Pout_W,r.Vdc_V,r.Ipk_A)
end
function restoreCase(m,previous)
ws=get_param(m,'ModelWorkspace'); ws.assignin('p',previous);
set_param(m,'Dirty','off')
end
