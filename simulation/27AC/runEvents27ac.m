function [T,waves]=runEvents27ac(part,outdir)
% Offline event sweep. Keep all original SLX files and their defaults.
% runEvents27ac                    full sweep
% runEvents27ac(1:4,tempdir)        selected rows, without plotting
if nargin<2, outdir=fullfile(fileparts(mfilename('fullpath')),'results'); end
if ~isfolder(outdir),mkdir(outdir);end
C={};
for m=1:4
    C=[C;{m 24 'shed';m 24 'partial';m 24 'overload';m 48 'off'}]; %#ok<AGROW>
end
for m=1:2
    C=[C;{m 24 'zero';m 48 'shed';m 48 'isolate';m 24 'fault';m 24 'trip'}]; %#ok<AGROW>
end
for m=3:4
    C=[C;{m 24 'sag';m 48 'sag';m 24 'ovp'}]; %#ok<AGROW>
end
C=[C;{4 48 'phaseU'}];
% Check numerical sensitivity for the 24 V disconnection and UV fault.
fine=[1 5 20 21]; C=[C;C(fine,:)];
ns=[50*ones(size(C,1)-numel(fine),1);25*ones(numel(fine),1)];
% AC overvoltage response, reduced LC, and the original bus setting.
C=[C;{1 24 'acTrip';1 24 'absorb';2 24 'acTrip';2 24 'absorb';...
    1 24 'reduced';3 24 'reduced';1 24 'shed';3 24 'shed';1 24 'absorb'}];
ns=[ns;50*ones(8,1);25]; vb=100*ones(size(ns)); vb(44:45)=85;
C=[C;{1 48 'dcLoss';2 48 'dcLoss';3 24 'longStep';4 24 'longStep'}];
ns=[ns;50*ones(4,1)];vb=[vb;100*ones(4,1)];
if nargin<1 || isempty(part), part=1:size(C,1); end
waves=cell(numel(part),1); rows=cell(size(waves));
for j=1:numel(part)
    k=part(j);
    fprintf('Case %d / %d\n',k,size(C,1));
    [r,waves{j}]=event27ac(C{k,:},ns(k)/1e9,vb(k));
    r.ID=k;rows{j}=r;
    if numel(part)~=size(C,1)
        d=waves{j}; save(fullfile(outdir,sprintf('event%02d.mat',k)),'r','d');
    end
end
T=struct2table(vertcat(rows{:}));
if isequal(part,1:size(C,1)), saveEvents27ac(T,waves,outdir); end
end
