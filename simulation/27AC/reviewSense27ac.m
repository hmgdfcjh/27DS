function T=reviewSense27ac(outputDir)
% Two-terminal caps across the six comparator pairs make a ring. In order:
% U_L V_H W_L U_H V_L W_H. A balanced differential excitation occupies
% eigenvalue 3 of the ring Laplacian, so tau=R*(3*Cd+Cpar) for equal parts.
% Common-mode step, ideal bias taps, nominal matched 99.8k / 1k dividers.
% Stray capacitances are assumptions. No kickback, clamps, plane coupling
% or comparator dynamics. Dataset reports sampled peaks, not error bounds.
if nargin==0,outputDir='';end
R=99800/100.8; headroom=(9.72531258-sqrt(2)*6)/100.8;
B=eye(6)-circshift(eye(6),1,1);
assert(isequal(round(sort(eig(B'*B)))',[0 1 1 3 3 4]))
bits=dec2bin(0:63,6)-'0';
% [C to ground, C across differential pair, Cpar low, Cpar high], pF
variants=[22 0 0 0;22 0 3 4;0 22 3 4;0 100 3 3.5;0 100 3 4;0 100 3 5;0 220 3 4];
k=0; t=[0:.2:60 61:2:500 510:10:4000];
for j=1:size(variants,1)
    c=variants(j,:); worst=0; samples=0;
    for sw=0:63
        cp=c(3)+(c(4)-c(3))*bits(sw+1,:);
        for tol=0:63
            caps=0.95+0.1*bits(tol+1,:);
            % C in pF, dimensionless eigensystem, RC in ns.
            C=diag(cp+c(1)*caps)+B'*diag(c(2)*caps)*B;
            [Q,D]=eig(R*C*.001);
            tr=abs((B*Q.*sum(Q,1))*exp(-t./diag(D)));
            [peak,idx]=max(tr(:)); samples=samples+1;
            if peak>worst
                worst=peak; [leg,tx]=ind2sub(size(tr),idx);
                tp=t(tx); parCode=sw; tolCode=tol;
            end
        end
        if c(3)==c(4), break; end
    end
    for step=[12 24 85]
        dv=step/100.8*worst; k=k+1;
        cases(k)=struct('Step_V',step,'Shunt_pF',c(1),'Cdiff_pF',c(2),... %#ok<AGROW>
            'ParLow_pF',c(3),'ParHigh_pF',c(4),'Samples',samples,...
            'DiffTau_ns',R*.001*(c(1)+mean(c(3:4))+3*c(2)),...
            'Peak_ns',tp,'Spike_mV',dv*1e3,'After6mV_mV',1e3*(headroom-dv-.006),...
            'ParCode',parCode,'CapCode',tolCode,'Pair',leg);
    end
end
T=struct2table(cases);
assert(abs(T.Spike_mV(3)-31.0345)<.005)
if strlength(string(outputDir))
    writetable(T,fullfile(outputDir,'sense.csv'))
end
end
