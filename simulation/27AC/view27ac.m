function fig=view27ac(mode,Vac)
% VIEW27AC Browse measured signals without re-running the switching models.
if nargin<1, mode=1; end
if nargin<2, Vac=24; end
s=load(fullfile(fileparts(mfilename('fullpath')),'results','waveforms.mat'));
names={'单相逆变','三相逆变','单相 PFC','三相有源整流'};
volts=[24 36 48];
assert(ismember(mode,1:4) && ismember(Vac,volts))
dark=[.06 .16 .25]; palette=[.03 .37 .78;.85 .32 .06;.00 .52 .44];
font='Microsoft YaHei';
fig=figure('NumberTitle','off','Name','27AC   |   Simulink 波形回看',...
    'Color','white','Position',[80 90 1160 725],'MenuBar','none','ToolBar','figure');
control('text',[.03 .913 .11 .055],'27AC',18);
m=control('popupmenu',[.15 .917 .165 .045],names,11); m.Value=mode;
u=control('popupmenu',[.33 .917 .105 .045],{'24 V','36 V','48 V'},11);
u.Value=find(Vac==volts);
info=control('text',[.45 .915 .535 .045],'',11);
ax=gobjects(3,2);
for col=1:2
    for row=1:3
        ax(row,col)=axes('Parent',fig,'Position',[.082+.495*(col-1) .685-.293*(row-1) .395 .161]);
    end
end
m.Callback=@refresh; u.Callback=@refresh; refresh();
    function c=control(style,pos,str,sz)
        c=uicontrol(fig,'Style',style,'Units','normalized','Position',pos,'String',str,...
            'FontName',font,'FontSize',sz,'ForegroundColor',dark,'BackgroundColor','w');
    end
    function refresh(varargin)
        sel=m.Value; idx=find(s.T.Mode==sel & s.T.Vac_V==volts(u.Value));
        d=s.data{idx}; T=s.T(idx,:); z=d.zoom;
        cap=sprintf('输出 %.2f W     |     母线 %.3f Vpp     |     峰值 %.2f A',T.Pout_W,T.VdcPP_V,T.Ipk_A);
        if sel>2, cap=[cap sprintf('     |     PF %.5f',T.PF)]; end
        info.String=cap;
        lineNames={'UV','VW','WU'}; phaseNames={'U','V','W'};
        idir='流出'; if sel>2, idir='流入'; end
        draw(1,1,d.v,'交流线电压  /  V',lineNames(1:size(d.v,2)));
        draw(2,1,d.i,['电感电流  /  A    正向为' idir],phaseNames(1:size(d.i,2)));
        draw(3,1,d.dc,'直流母线  /  V',{});
        draw(1,2,z.v,'UV 线电压  /  V',{});
        draw(2,2,z.i,'U 相电感电流  /  A',{});
        draw(3,2,z.g+[2 0],'U 相互补指令',{});
        set(ax(3,2),'YLim',[-0.25 3.25],'YTick',0:3,'YTickLabel',{'下 0','下 1','上 0','上 1'},'FontName',font);
        xlabel(ax(3,1),'末个工频周期  /  ms','FontName',font);
        xlabel(ax(3,2),sprintf('开关局部时间  /  µs     起点 %.3f ms',z.start_s*1000),'FontName',font);
        linkaxes(ax(:,1),'x'); linkaxes(ax(:,2),'x');
        function draw(r,c,x,caption,labels)
            a=ax(r,c); cla(a,'reset');
            if c==1
                plot(a,d.t*1e3,x,'LineWidth',1.1); xlim(a,[0 20]);
            elseif r==3
                stairs(a,z.t*1e6,x,'LineWidth',1.2); xlim(a,[0 100]);
            else
                plot(a,z.t*1e6,x,'LineWidth',1.35); xlim(a,[0 100]);
            end
            colororder(a,palette);
            set(a,'Box','off','XGrid','on','YGrid','on','GridAlpha',.12,'FontSize',10);
            title(a,caption,'FontName',font,'FontSize',11,'Color',dark);
            if numel(labels)>1
                pos=a.Position;
                key=legend(a,labels,'Orientation','horizontal','Box','off','Location','southoutside','FontName',font);
                a.Position=pos;
                key.Position(2)=pos(2)-0.061;
            end
        end
    end
end
