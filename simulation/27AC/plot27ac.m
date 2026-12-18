function plot27ac(data,T,outdir)
%PLOT27AC Export cycle and carrier views of the four switched 27AC circuits.
% Each row of T corresponds to one cell in data. No interactive figures.
names = {'单相逆变','三相逆变','单相整流 PFC','三相有源整流'};
font = 'Microsoft YaHei';
ink = [0.06 0.14 0.23]; muted = [0.30 0.39 0.47];
rule = [0.80 0.85 0.89];
ph = [0.03 0.37 0.78; 0.85 0.32 0.06; 0.00 0.52 0.44];
purple = [0.45 0.24 0.71];
width = 1640; height = 1100;
left = [278 748 1218]; w = 388; h = 164;
for detail = 0:1
    if detail
        voltage = 48;
        file = 'switching.png';
        heading = '开关周期局部波形';
        labels = {'U 相驱动指令','U 相电感电流  /  A','UV 线电压  /  V'};
        note = '横轴为局部时间（µs）    ·    上管蓝色、下管橙色，1 为导通指令    ·    电感纹波取完整测量区间的统计值';
    else
        voltage = 24;
        file = 'overview.png';
        heading = '满载工频波形';
        labels = {'交流线电压  /  V','电感电流  /  A','直流母线  /  V'};
        note = '横轴为末个工频周期内的时间（ms）    ·    电流正方向为逆变流出、整流流入    ·    母线纵轴逐行缩放';
    end
    fig = figure('Visible','off','Color','w','Units','pixels', ...
        'Position',[10 10 width height],'MenuBar','none','ToolBar','none', ...
        'InvertHardcopy','off','PaperPositionMode','auto');
    cleanup = onCleanup(@()close(fig));
    page = axes('Parent',fig,'Units','pixels','Position',[1 1 width height], ...
        'XLim',[0 width],'YLim',[0 height],'YDir','reverse','Visible','off');
    label(30,44,'27AC',31,ph(1,:),'bold');
    label(146,44,heading,29,ink,'bold');
    label(28,124,'运行模式',18,muted,'bold');
    setting = sprintf('%d V  交流有效值     /     200 W  目标输出     /     50 Hz  基波     /     50 kHz  开关',voltage);
    rightLabel = label(width-32,46,setting,18,muted,'normal');
    set(rightLabel,'HorizontalAlignment','right');
    line(page,[30 width-30],[85 85],'Color',ink,'LineWidth',1.1);
    for col = 1:3
        label(left(col),124,labels{col},18,ink,'bold');
    end
    if detail
        legendKey(1,{'上管','下管'},ph(1:2,:));
    else
        legendKey(1,{'UV','VW','WU'},ph);
        legendKey(2,{'U','V','W'},ph);
    end
    for mode = 1:4
        row = find(T.Mode==mode & T.Vac_V==voltage);
        assert(isscalar(row),'Expected one result per mode and voltage.');
        d = data{row};
        assert(d.mode==mode && d.Vac==voltage,'Waveforms and table differ.');
        y = 180 + 219*(mode-1);
        line(page,[30 width-30],[y-24 y-24],'Color',rule,'LineWidth',0.75);
        label(30,y+18,sprintf('%02d',mode),18,ph(1,:),'bold');
        label(65,y+18,names{mode},21,ink,'bold');
        label(30,y+60,sprintf('输出功率    %.1f W',T.Pout_W(row)),16,muted,'normal');
        if detail
            a = sprintf('电感纹波    %.3f App',T.ILswPP_A(row));
            b = sprintf('电流峰值    %.2f A',T.Ipk_A(row));
        else
            a = sprintf('母线波动    %.3f Vpp',T.VdcPP_V(row));
            if mode <= 2
                b = sprintf('UV 电压 THD    %.2f%%',T.THD_pct(row));
            else
                b = sprintf('输入 PF    %.5f',T.PF(row));
            end
        end
        label(30,y+93,a,16,muted,'normal');
        label(30,y+126,b,16,muted,'normal');
        if detail
            z = d.zoom;
            t = z.t(:)*1e6;
            series = {double(z.g(:,1:2))+[2 0],z.i(:),z.v(:)};
            colors = {ph(1:2,:),ph(1,:),purple};
            xmax = round(t(end)+(t(2)-t(1)),1);
        else
            t = d.t(:)*1e3;
            series = {d.v,d.i,d.dc(:)};
            colors = {ph,ph,purple};
            xmax = 20;
        end
        for col = 1:3
            ax = axes('Parent',fig,'Units','pixels', ...
                'Position',[left(col) height-y-h w h], ...
                'FontName',font,'FontUnits','pixels','FontSize',14, ...
                'Box','off','Color',[0.981 0.987 0.993], ...
                'XColor',muted,'YColor',muted,'TickLength',[0 0], ...
                'XGrid','on','YGrid','on','GridColor',rule,'GridAlpha',0.8, ...
                'NextPlot','add');
            s = series{col};
            for k = 1:size(s,2)
                if detail && col==1
                    stairs(ax,t,s(:,k),'LineWidth',1.25,'Color',colors{col}(k,:));
                else
                    plot(ax,t,s(:,k),'LineWidth',1.05,'Color',colors{col}(k,:));
                end
            end
            xlim(ax,[0 xmax]);
            if detail && col==1
                set(ax,'YLim',[-0.32 3.32],'YTick',0:3,'YTickLabel',{'0','1','0','1'});
            elseif ~detail && col<=2
                limit = [40 15];
                lim = max(limit(col),ceil(1.04*max(abs(s(:)))));
                set(ax,'YLim',[-lim lim]);
            else
                lo = min(s(:)); hi = max(s(:));
                gap = max(0.11*(hi-lo),0.003);
                ylim(ax,[lo-gap hi+gap]);
            end
        end
    end
    line(page,[30 width-30],[1041 1041],'Color',rule);
    label(30,1070,note,16,muted,'normal');
    tag = label(width-32,1070,'MATLAB / Simulink      R2022a',16,muted,'normal');
    set(tag,'HorizontalAlignment','right');
    print(fig,fullfile(outdir,file),'-dpng','-r150');
    clear cleanup
end

    function txt = label(x0,y0,str,sz,clr,weight)
        txt = text(page,x0,y0,str,'Color',clr,'FontName',font,'FontUnits','pixels', ...
            'FontSize',sz,'FontWeight',weight,'VerticalAlignment','middle', ...
            'Interpreter','none');
    end

    function legendKey(column,keys,palette)
        for n = 1:numel(keys)
            x0 = left(column)+w-69*(numel(keys)-n+1);
            line(page,[x0 x0+20],[124 124],'Color',palette(n,:),'LineWidth',2);
            label(x0+26,124,keys{n},14,muted,'normal');
        end
    end
end
