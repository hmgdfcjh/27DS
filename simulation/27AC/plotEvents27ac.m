function plotEvents27ac(waves,outdir)
% Two time scales. Instantaneous fault samples or carrier-wise envelopes.
font='Microsoft YaHei'; red=[.80 .20 .13]; blue=[.05 .35 .75]; green=[.02 .52 .41]; ink=[.06 .16 .26];
f=figure('Visible','off','Units','pixels','Position',[20 20 1480 1120],...
    'Color','w','PaperPositionMode','auto','InvertHardcopy','off');
clean=onCleanup(@()close(f));
note(.053,.933,.82,.05,'27AC    /    突发工况与保护对照',24,ink)
note(.055,.899,.9,.04,'母线设定 100 V     ·     事件前 200 W     ·     50 kHz     ·     0 时刻施加扰动     ·     实线为 Simulink 仿真',12,ink)
a=panel(1,'01    单相 24 V 峰值甩载','UV 电压  /  V','时间  /  µs',[-20 300]);
fast(a,1,4,red);fast(a,38,4,blue);fast(a,39,4,green);
key(a,{'原控制','过压关断','关断＋吸能假设'})
a=panel(2,'02    单相 24 V 输出近短路','电感电流绝对值  /  A','时间  /  µs',[-25 475]);
fast(a,20,2,red);fast(a,21,2,blue);
yline(a,15,':','Color',ink); key(a,{'无保护','15 A 检出＋2 µs 延迟'})
a=panel(3,'03    单相逆变 48 V 停机','母线电压  /  V','时间  /  ms',[-10 80]);
slow(a,4,'dc',red);slow(a,19,'dc',blue);
key(a,{'只封锁 PWM','同步关闭直流源'})
a=panel(4,'04    单相 PFC 24 V 直流负载断开','母线电压  /  V','时间  /  ms',[-10 80]);
slow(a,9,'dc',red);slow(a,29,'dc',blue);
key(a,{'原控制','110 V 检出＋20 µs 延迟'})
a=panel(5,'05    单相 PFC 24 V 输入跌至 50%','电感电流包络  /  A','时间  /  ms',[-10 65]);
slow(a,27,'i',blue); xline(a,20,'--','Color',green,'LineWidth',1.3);yline(a,15,':','Color',red)
key(a,{'每周期峰值','20 ms 恢复输入'})
a=panel(6,'06    单相 PFC 48 V 封锁 PWM','电感电流包络  /  A','时间  /  ms',[-10 110]);
slow(a,12,'i',blue);
yyaxis(a,'right'); slow(a,12,'dc',red); a.YColor=red; ylabel(a,'母线电压  /  V','FontName',font)
yyaxis(a,'left'); a.YColor=blue; key(a,{'每周期峰值','母线电压'})
note(.055,.008,.91,.033,'保护与吸能支路仅用于对照，原 P1 未安装。下排电流为每 20 µs 内的最大绝对值。图中近短路电流不含交流电容直接放电。',11,ink)
print(f,fullfile(outdir,'events.png'),'-dpng','-r125')
    function a=panel(id,tit,yl,xl,xr)
        a=axes('Parent',f,'Position',[.074+.487*mod(id-1,2) .695-.285*floor((id-1)/2) .371 .151],...
            'NextPlot','add','FontName',font,'FontSize',10,'XColor',ink,'YColor',ink,'Box','off',...
            'XGrid','on','YGrid','on','GridAlpha',.16);
        xlim(a,xr); title(a,tit,'FontName',font,'FontSize',14,'FontWeight','bold','Color',ink);
        ylabel(a,yl,'FontName',font); xlabel(a,xl,'FontName',font);
    end
    function fast(a,k,col,c)
        w=waves{k}; plot(a,w.us,w.fast(:,col),'Color',c,'LineWidth',1.5);
    end
    function slow(a,k,field,c)
        w=waves{k}; plot(a,w.t_ms,w.(field),'-','Color',c,'LineWidth',1.4);
    end
    function key(a,labels)
        pos=a.Position; l=legend(a,labels,'Box','off','Location','southoutside',...
            'FontName',font,'FontSize',10,'Orientation','horizontal','AutoUpdate','off');
        a.Position=pos; l.Position(2)=pos(2)-.076;
        xline(a,0,':','Color',[.3 .4 .5]);
    end
    function note(x,y,w,h,t,sz,c)
        annotation(f,'textbox',[x y w h],'String',t,'FontSize',sz,'Color',c,...
            'FontName',font,'EdgeColor','none','VerticalAlignment','middle');
    end
end
