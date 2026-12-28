# GPU do troika (Mali-G72): estado e primeiro teste

Estado em 2026-12-27: **a GPU ainda não foi testada no aparelho** (só a tabela de tensões foi lida). O driver é o do A50 (`core/drivers/gpu/hakios.mali.c/.cpp`),
com travas próprias para o troika. Sem `mali=N` ele não toca em nada.

## Device tree do troika contra o port do A50

| Item | Device tree do troika | Driver (`mali_soc=9610`) |
|---|---|---|
| GPU | `mali@11500000`, 0x5000 bytes | igual |
| Domínio de energia | `pd-g3d@11864060`, `need_smc` 0x11410204 | igual |
| Status do domínio | `gpu_pmu_status_reg_offset` 0x4064, máscara 0xF | igual |
| Regulador `vdd_g3d` | S2MPU09 **BUCK5**, limites 500000 a 1200000 uV | BUCK5 (CTRL 0x20, OUT 0x21) |
| Clocks da tabela DVFS (MHz) | 260, 338, 385, 455, 572, 683, 764, 839, 949, 1053 | o troika não muda o clock |
| Tensão por clock | não está no device tree; lida da fvmap do chip ([TABELA-DVFS.md](TABELA-DVFS.md)) | o troika não muda a tensão |
| `gpu_default_voltage` | 800000 uV (margem `gpu_voltage_offset_margin` 37500 uV) | não usado |

As tensões por clock vêm das tabelas ASV/fvmap de **cada chip**. As do A50 (`mali_mhz=683 mali_uv=750000`) são
daquele exemplar: não usar no troika. Neste chip, 683 MHz pede 700 mV e 260 MHz pede 581,25 mV.

## O que o driver faz no troika

O troika é reconhecido pelo nome da plataforma do loader (`/arm-io` `device_type`). Vale para qualquer boot-arg:

- Endereços do 9610, mesmo sem `mali_soc`/`acpm_soc`. Antes, `mali=1` sozinho usava os do S9.
- A tensão nunca é escrita (`mali_uv` é ignorado) e a PLL_G3D nunca é programada: ficam como o bootloader
  deixou. Antes, o padrão era subir o BUCK5 a 950 mV.
- Sem governador (`mali_gov` ignorado).
- ACPM só com `mali_acpm=1 acpm_soc=9610`, e só para ler o BUCK5.
- `mali=2` ou mais exige `mali_troika=1`; sem isso, roda só o passo 1.
- Domínio G3D desligado só é ligado com `mali_troika=2`.
- Um domínio ligado pelo driver fica ligado até reiniciar: os registradores do desligamento no código são os do S9.

## Primeiro teste: só leitura (`mali=1`)

Aparelho frio, carregado, na mão. Só `fastboot boot` (RAM), nunca `flash`.

    cd core
    make troika_defconfig && LC_ALL=C make kernel
    devices/troika/mkimage.sh -b /caminho/troika/boot/boot_stock.img -o xnu-troika.img tmu9610=3 tmu_log=5 mali=1
    fastboot boot xnu-troika.img

Os argumentos dados ao `mkimage.sh` substituem os do defconfig: por isso `tmu9610=3` vai junto. A linha
`mkimage.sh: boot-args:` deve mostrar os três. Se faltar `loader.efi` ou `userland/hello`, ver [BOOT.md](BOOT.md).
Os oito núcleos já passaram no aparelho, mas os testes da GPU ficam em um só (o padrão), para mudar uma coisa por
vez. Se o `make kernel` falhar em `lldbmacros` com `'python': No such file or directory`, ponha no `PATH` um `python`
apontando para o `python3`.

O passo 1 lê o PMU e o CMU_G3D. Não escreve e não lê a GPU.

### O que esperar no log

Na tela e depois em `console-ramoops-0` pelo TWRP (ver [BOOT.md](BOOT.md)):

    mali: the Motorola One Action's Mali-G72: steps 1 to 1 of 9 (mali=1)
    mali: step 1: what the boot left, read only
    mali: 1: mapping the PMU (0x11860000), CMU_G3D (0x11430000) and the GPU (0x11500000); ...
    mali: 1: reading the PMU's G3D configuration (0x11864060) and status (0x11864064)
    mali: 1: G3D configuration 0x..., status 0x...: the domain is on | off
    mali: 1: PLL_G3D as found: PLL_CON0 0x...: M .., P .., S .., ... MHz from 26 MHz; enabled, stable; ...
    mali: 1: CMU_G3D +0x100 ..., MUX_CLK_G3D_BUSD ..., DIV_CLK_G3D_BUSD ..., DIV_CLK_G3D_BUSP ...
    mali: step 1: done
    mali: came up to step 1 of 9: not there for programs

Anotar: domínio `on` ou `off`, e se a PLL está `enabled, stable` e em quantos MHz. Se o log parar numa linha
`reading ...`, aquele bloco não responde: segurar o power e não avançar.

## Testes seguintes, um por boot

Só avançar com o log do anterior em mãos.

| Teste | Argumentos (além de `tmu9610=3 tmu_log=5`) | Faz | Condição |
|---|---|---|---|
| 2 | `mali=1 mali_acpm=1 acpm_soc=9610` | lê CTRL e OUT do BUCK5 (mensagem ao APM pelo ACPM) | teste 1 sem travar |
| 3 | `mali=4 mali_troika=1` | lê GPU_ID; com o domínio já ligado, nada é escrito | domínio `on`, PLL `enabled, stable` |
| 4 | `mali=6 mali_troika=1` | reset e liga os núcleos | teste 3 leu um G72 |
| 5 | `mali=9 mali_troika=1` | dois jobs e o serviço para programas | teste 4 |

No teste 2, esperar `ACPM: BUCK5 (vdd_g3d) as found: CTRL ..., OUT ... = ... mV`. Comparar com a tabela: o OUT deve
ser pelo menos a tensão do clock em que o teste 1 achou a PLL (260 MHz: 581,25 mV). Se for menor, **não** fazer o teste 3. No teste 3, `mali: 4: GPU_ID
0x6221....`. No teste 5, `the GPU ran it` duas vezes.

Se o teste 1 disser `off`, **parar** e revisar antes de usar `mali_troika=2`: ligar o domínio (PMU, SMC ao EL3,
divisores de barramento) não foi conferido no troika.

## Riscos

Na tensão e no clock do bootloader não há sobretensão. O risco é a GPU não responder: no S9, ler e resetar a GPU
na tensão do boot travou o SoC. A recuperação é segurar o power; nada é gravado.

## Pendências

- Subir o clock: a fvmap já foi lida ([TABELA-DVFS.md](TABELA-DVFS.md)); falta o BUCK5 do boot (teste 2) e mudar o driver.
- O desligamento do domínio usa offsets do PMU do 9810 também quando `mali_soc=9610` no A50.
