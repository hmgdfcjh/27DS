function p = config27ac(mode,Vac,dt)
% P1 rated operating point. Single phase is UV. Three phase is line to line.
if nargin<3, dt=50e-9; end
validateattributes(mode,{'numeric'},{'scalar','integer','>=',1,'<=',4})
validateattributes(Vac,{'numeric'},{'scalar','real','>=',24,'<=',48})
names={'ac27_inv1','ac27_inv3','ac27_pfc1','ac27_afe3'};
p.name=names{mode}; p.mode=mode; p.rect=mode>=3; p.n=2+(mod(mode,2)==0);
p.Vac=Vac; p.Vdc=85; p.P=200; p.f=50; p.fs=50e3; p.T=1/p.fs;
p.dt=dt; p.N=round(p.T/dt); p.dead=round(100e-9/dt); p.stop=0.16;
assert(abs(dt*p.N-p.T)<1e-14 && abs(dt*p.dead-100e-9)<1e-14)
p.L=330e-6; p.DCR=20e-3; p.Ron=24e-3;
p.Cdc=4*680e-6+3*1e-6; p.Rbleed=1/(1/1e4+1/1e5);
p.Cac=2.2e-6; p.Rac=1e5; p.Rload=Vac^2/p.P; p.Rdc=p.Vdc^2/p.P;
if p.n==2
    p.phi=[0;pi]; p.Vpk=sqrt(2)*Vac/2; p.Irms=p.P/Vac;
else
    p.phi=[0;-2*pi/3;2*pi/3]; p.Vpk=sqrt(2/3)*Vac; p.Irms=p.P/(sqrt(3)*Vac);
end
p.half=round(p.fs/(2*p.f));
p.P0=p.P+p.n*(p.DCR+p.Ron)*p.Irms^2+p.Vdc^2/p.Rbleed;
end
