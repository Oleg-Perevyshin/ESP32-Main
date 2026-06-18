<!-- src/routes/ui-constructor/PreviewUI.svelte -->
<script lang="ts">
  import { onMount } from 'svelte'
  import * as UI from 'poe-svelte-ui-lib'
  import { DeviceStore } from '../stores/DeviceStore'
  import { WebSocketStore } from '../stores/WebSocketStore'
  import { UIAreaCols, type IDevice, type IModule, type IReqDeviceData, type IWebSocketStatus } from '../stores/Interfaces'
  import { t } from './locales/i18n'
  import Arrow from '../appIcons/ArrowIcon.svelte'
  import { crc32, uint8ArrayToBase64 } from './Utils/Common'

  let selectedModule: IModule | null = $state(null)
  let currentDevice: IDevice | null = $derived(DeviceStore.getApiData())
  let StatusData: IWebSocketStatus | null = $state(null)
  let expandedBlock: number | null = $state(null)

  const DevSN = $derived(currentDevice?.DevSN)

  let pendingChunkIndex: number | null = $state(null)
  let chunkSize: number | null = $state(null)
  let uploadError: 'start' | 'chunk' | 'timeout' | null = $state(null)
  let isUploading = $state(false)
  let currentUploadStartTime: null | number = $state(null)

  let joinGroupFetched = $state(false)
  let moduleListFetched = $state(false)

  onMount(() => {
    /* Подписки на состояние */
    const subscriptions = {
      Device: DeviceStore.subscribe((store) => (currentDevice = store.apiData)),

      WebSocket: WebSocketStore.subscribe(async (state) => {
        /* Подключились к группе изделия, запрашиваем состав изделия (список модулей: [{DevSN, DevName, DevFW},...,{DevSN, DevName, DevFW}]) */
        if (DevSN && !joinGroupFetched) {
          joinGroupFetched = true /* Запрос на присоединение к группе выполнен */
          WebSocketStore.sendPacket('GET', 'ModuleList', { DevSN })
        }

        /* Получение списка модулей */
        if (
          state.lastResponse?.HEADER === 'OK!' &&
          state.lastResponse.ARGUMENT === 'ModuleList' &&
          'DevSN' in state.lastResponse.VALUE &&
          state.lastResponse.VALUE.DevSN === DevSN &&
          !moduleListFetched
        ) {
          moduleListFetched = true
          const { DevSN, Payload } = state.lastResponse.VALUE as IReqDeviceData
          console.log('INFO', 'Device Interface Page', 'Получен ModuleList, загружаем данные модулей', {
            moduleCount: Array.isArray(Payload) ? Payload.length : 0,
          })
          // await getDevicesAPI(
          //   (Payload as { ModuleID: number; ModuleSN: string; ModuleName: string; ModuleFW: number }[]).map((m) => ({
          //     ...m,
          //     ModuleFW: m.ModuleFW / 100,
          //   })),
          // )
          DeviceStore.update((current) => ({ ...current, dynamicValues: { ...current.dynamicValues, [`${DevSN}|ModuleList`]: Payload } }))
        }

        /* Обновление динамических значений */
        if (
          state.lastResponse?.HEADER === 'OK!' &&
          state.lastResponse.ARGUMENT === 'Data' &&
          'DevSN' in state.lastResponse.VALUE &&
          state.lastResponse.VALUE.DevSN === DevSN
        ) {
          const { ModuleSN, Payload } = state.lastResponse.VALUE as IReqDeviceData
          if (Payload && typeof Payload === 'object') {
            console.log('INFO', 'Device Interface Page', 'Обновление динамических значений', { ModuleSN, updatedCount: Object.keys(Payload).length })

            Object.entries(Payload).forEach(([key, value]) => {
              const dynamicKey = `${ModuleSN}|${key}`
              // Обновляем только если значение из API отличается от текущего
              const currentDynamicValues = $DeviceStore.dynamicValues
              if (currentDynamicValues[dynamicKey] !== value) {
                DeviceStore.update((store) => ({
                  ...store,
                  dynamicValues: { ...store.dynamicValues, [dynamicKey]: value },
                }))
              }
            })
            // console.log($DeviceStore.dynamicValues)
          }
          StatusData = state.status
        }

        /* Обработчик загрузки файла */
        if (
          state.lastResponse?.ARGUMENT === 'UploadStart' &&
          !(currentUploadStartTime !== null && state.lastResponse.timestamp < currentUploadStartTime)
        ) {
          if (state.lastResponse.HEADER === 'OK!' && 'Payload' in state.lastResponse.VALUE) {
            const { Payload } = state.lastResponse.VALUE as IReqDeviceData
            if ('ChunkSize' in Payload) {
              chunkSize = Payload.ChunkSize as number
              console.log('INFO', 'Device Interface Page', 'Получен ChunkSize для загрузки', { chunkSize })
            }
          }
          if (state.lastResponse.HEADER === 'ER!') {
            uploadError = 'start'
            console.log('ERR', 'Device Interface Page', 'Ошибка старта загрузки файла')
          }
        }
        if (
          state.lastResponse?.ARGUMENT === 'UploadProcess' &&
          !(currentUploadStartTime !== null && state.lastResponse.timestamp < currentUploadStartTime)
        ) {
          if (state.lastResponse.HEADER === 'OK!' && 'Payload' in state.lastResponse.VALUE) {
            const { Payload, ModuleSN } = state.lastResponse.VALUE as IReqDeviceData
            if ('ChunkIndex' in Payload && pendingChunkIndex === Payload.ChunkIndex) {
              pendingChunkIndex = null
              console.log('INFO', 'Device Interface Page', 'Получено подтверждение чанка', { chunkIndex: Payload.ChunkIndex })
            }
            Object.entries(Payload)
              .filter(([key]) => key !== 'ChunkIndex')
              .forEach(([key, value]) => {
                DeviceStore.update((store) => ({ ...store, dynamicValues: { ...store.dynamicValues, [`${ModuleSN}|${key}`]: value } }))
              })
          }
          if (state.lastResponse.HEADER === 'ER!') {
            uploadError = 'chunk'
            console.log('ERR', 'Device Interface Page', 'Ошибка при отправке чанка')
          }
        }
      }),
    }

    /* Очистка подписок и обработчиков событий */
    return () => {
      Object.values(subscriptions).forEach((unsubscribe) => unsubscribe())
      WebSocketStore.update((store) => ({ ...store, valueContent: store.valueContent.set(DevSN ?? '', []) }))
    }
  })

  /* Запрашиваем данные обо всех модулях в изделии из каталога */
  const getDevicesAPI = async (moduleList: { ModuleID: number; ModuleSN: string; ModuleName: string; ModuleFW: string }[]): Promise<boolean> => {
    // try {
    //   if (!moduleList?.length) throw new Error('Список модулей пуст')
    //   const modulesApi: IModule[] = []
    //   const moduleRequests = moduleList.map(async (module) => {
    //     const ModuleBusID = module.ModuleID
    //     const ModuleSN = module.ModuleSN
    //     const ModuleName = module.ModuleName
    //     const ModuleFW = module.ModuleFW
    //     if (!ModuleBusID || !ModuleSN || !ModuleName || !ModuleFW) throw new Error('Недостаточно данных в списке модулей')
    //     const CatDevID = ModuleSN.substring(0, 12)
    //     const moduleData: IModule = {
    //       DevID: '',
    //       Icon: '',
    //       Brief: '',
    //       VerFW: '',
    //       Versions: [],
    //       ModuleID: ModuleBusID,
    //       ModuleSN: ModuleSN,
    //       ModuleName: ModuleName,
    //       ModuleFW: ModuleFW,
    //       UIBlocks: [],
    //       Status: null,
    //     }
    //     const responseData = await API_CatalogDevice(CatDevID, currentLang, ModuleFW)
    //     if (!responseData?.catalog) return moduleData
    //     const { API } = responseData.catalog
    //     let parsedAPI: UI.UIComponent[] = []
    //     try {
    //       if (API) {
    //         const byteArray = new Uint8Array(Object.values(API))
    //         const decoder = new TextDecoder('utf-8')
    //         const yamlText = decoder.decode(byteArray)
    //         parsedAPI = yaml.load(yamlText) as UI.UIComponent[]
    //       } else {
    //         throw new Error(`API данные отсутствуют для модуля: ${ModuleSN}`)
    //       }
    //     } catch (error) {
    //       console.error('Ошибка парсинга YAML', error)
    //       throw new Error(`Ошибка обработки данных для модуля: ${ModuleSN}`)
    //     }
    //     Object.assign(moduleData, {
    //       DevID: responseData.catalog.CatalogID || '',
    //       Icon: responseData.catalog.Icon || '',
    //       Brief: responseData.catalog.Brief || '',
    //       VerFW: responseData.catalog.VerFW || '',
    //       Versions: responseData.catalog.Versions,
    //       UIBlocks: parsedAPI,
    //     })
    //     return moduleData
    //   })
    //   const resolvedModules = await Promise.all(moduleRequests)
    //   modulesApi.push(...resolvedModules)
    //   /* Обновляем dynamicValues без потери старых */
    //   DeviceStore.update((store) => {
    //     const updatedValues = { ...store.dynamicValues }
    //     for (const module of modulesApi) {
    //       const { ModuleSN, UIBlocks, Versions } = module
    //       if (Array.isArray(UIBlocks)) {
    //         for (const component of UIBlocks) {
    //           const id = component.properties?.id
    //           if (component.type !== 'Accordion' && id) {
    //             const key = `${ModuleSN}|${id}`
    //             if (!(key in updatedValues)) updatedValues[key] = component.type === 'Switch' ? 1 : ''
    //           }
    //         }
    //         const versionKey = `${ModuleSN}|VerFW-S`
    //         updatedValues[versionKey] = Versions.map((opt) => ({
    //           id: opt.VerFW || crypto.randomUUID(),
    //           name: opt.VerFW || '',
    //           value: opt.VerFW,
    //         }))
    //       }
    //     }
    //     return {
    //       ...store,
    //       dynamicValues: updatedValues,
    //       apiData: {
    //         ...store.apiData,
    //         Modules: modulesApi,
    //         DevID: modulesApi[0]?.DevID || '',
    //         Icon: modulesApi[0]?.Icon || '',
    //         DevSN: modulesApi[0]?.ModuleSN || '',
    //         DevName: modulesApi[0]?.ModuleName || '',
    //         DevFW: modulesApi[0]?.ModuleFW || '',
    //         VerFW: modulesApi[0]?.VerFW || '',
    //         Brief: modulesApi[0]?.Brief || '',
    //         IsOnline: true,
    //       },
    //     }
    //   })
    //   return true
    // } catch (error) {
    //   console.error('Ошибка получения данных о модулях', error)
    //   return false
    // }
  }

  const handleFileUpload = async (event: Event) => {
    if (isUploading) return console.log('WARN', 'Device Interface Page', 'Пропущена загрузка: уже в процессе')

    const target = event.target as HTMLInputElement
    const file = target.files?.[0]
    if (!file || !DevSN || !selectedModule?.ModuleSN) return console.log('WARN', 'Device Interface Page', 'Пропущена загрузка: недостаточно данных')

    if (file.name.length > 14) {
      console.log('WARN', 'Device Interface Page', 'Пропущена загрузка: имя файла слишком длинное', { name: file.name })
      return console.log('Длина имени файла должна быть не более 14 символов')
    }

    isUploading = true
    currentUploadStartTime = Date.now()
    console.log('INFO', 'Device Interface Page', 'Начало загрузки файла', { name: file.name, size: file.size })

    let timeoutId: ReturnType<typeof setTimeout> | null = null

    const waitFor = async (condition: () => boolean, errorMsg: string, timeoutMs = 5000): Promise<void> => {
      return new Promise((resolve, reject) => {
        timeoutId = setTimeout(() => {
          uploadError = 'timeout'
          reject(new Error(errorMsg))
        }, timeoutMs)

        const check = () => {
          if (condition()) {
            if (timeoutId) clearTimeout(timeoutId)
            resolve()
          } else if (!uploadError) {
            setTimeout(check, 30)
          } else {
            if (timeoutId) clearTimeout(timeoutId)
            reject(new Error(uploadError))
          }
        }
        check()
      })
    }

    try {
      /* Отправляем UploadStart и ждём OK! с ChunkSize */
      WebSocketStore.sendPacket('SET', 'UploadStart', {
        DevSN,
        ModuleSN: selectedModule.ModuleSN,
        FileName: file.name,
        FileExtension: file.name.split('.')[1],
        FileSize: file.size,
      })

      await waitFor(() => chunkSize !== null || uploadError !== null, 'Таймаут ожидания UploadStart', 5000)
      if (uploadError === 'start' || (chunkSize && chunkSize < 1) || (uploadError === null && chunkSize === null)) {
        console.log('ERR', 'Device Interface Page', 'Критическая ошибка старта загрузки')
        throw new Error('Ошибка старта загрузки')
      }

      const totalChunks = Math.ceil(file.size / chunkSize!)
      console.log('INFO', 'Device Interface Page', 'Начало отправки чанков', { totalChunks })

      /* Отправляем чанки с повторами */
      for (let index = 0; index < totalChunks; index++) {
        let retryCount = 0
        const maxRetries = 3

        while (retryCount <= maxRetries) {
          if (uploadError) throw new Error(`Ошибка при отправке чанка ${index}`)
          if (index > 0) {
            await waitFor(() => pendingChunkIndex === null || uploadError !== null, `Таймаут ожидания ACK чанка ${index - 1}`, 5000)
            if (uploadError) throw new Error(`Ошибка после ожидания ACK чанка ${index - 1}`)
          }
          const start = index * chunkSize!
          const end = Math.min(start + chunkSize!, file.size)
          const chunk = file.slice(start, end)
          const arrayBuffer = await chunk.arrayBuffer()
          pendingChunkIndex = index
          WebSocketStore.sendPacket('SET', 'UploadProcess', {
            DevSN,
            ModuleSN: selectedModule.ModuleSN,
            ChunkIndex: index,
            Data: uint8ArrayToBase64(new Uint8Array(arrayBuffer)),
          })
          await waitFor(() => pendingChunkIndex === null || uploadError !== null, `Таймаут ожидания ACK чанка ${index}`, 5000)

          /* Успех — выходим из цикла повторов */
          if (pendingChunkIndex === null && uploadError === null) break

          /* Если ошибка — увеличиваем счётчик */
          if (uploadError) {
            retryCount++
            if (retryCount > maxRetries) {
              console.log('ERR', 'Device Interface Page', `Чанк ${index} не удался после ${maxRetries} попыток`)
              throw new Error(`Чанк ${index} не удался после ${maxRetries} попыток`)
            }
            console.log('WARN', 'Device Interface Page', `Повторная отправка чанка ${index}`, { attempt: retryCount + 1 })
            uploadError = null
          }
        }
      }

      /* Финальный пакет */
      const fileArrayBuffer = await file.arrayBuffer()
      WebSocketStore.sendPacket('SET', 'UploadComplete', {
        DevSN,
        ModuleSN: selectedModule.ModuleSN,
        CRC32: crc32(new Uint8Array(fileArrayBuffer)),
      })

      console.log('INFO', 'Device Interface Page', 'Файл успешно загружен')
    } catch (error) {
      console.log('ERR', 'Device Interface Page', 'Загрузка прервана', error)
    } finally {
      console.log('INFO', 'Device Interface Page', 'Завершение загрузки (finally)')
      isUploading = false
      chunkSize = null
      pendingChunkIndex = null
      uploadError = null
      currentUploadStartTime = null
    }
  }

  /* Обработчики для UI компонентов */
  const handleUIComponentEvent = (
    handler: UI.IUIComponentHandler | null | undefined,
    DynamicVariable: string | null,
    DynamicVariableValue: boolean | string | number | number[] | object | null,
  ) => {
    if (!handler || !handler.Header || !handler.Argument || !handler.Variables) {
      console.error('handleUIComponentEvent: Отсутствуют обязательные данные')
      return
    }

    const packetValue: Record<string, boolean | string | number | number[] | object | null> = {}
    if (handler.Value) {
      try {
        const parsedValue = JSON.parse(handler.Value)
        Object.assign(packetValue, parsedValue)
      } catch {
        console.error('Invalid JSON in handler.Value', handler.Value)
      }
    } else {
      if (!DynamicVariable) {
        console.error('handleUIComponentEvent: Отсутствуeт DynamicVariable')
        return
      }
      const [DevSN, currentVarName] = DynamicVariable.split('|')
      const VARIABLES = Array.isArray(handler.Variables) ? handler.Variables : [handler.Variables]

      VARIABLES.forEach((variableName) => {
        const dynamicKey = `${DevSN}|${variableName}`
        const rawValue = variableName === currentVarName ? DynamicVariableValue : DeviceStore.getDynamicValue(dynamicKey)
        packetValue[variableName] = rawValue
        DeviceStore.setDynamicValue(dynamicKey, rawValue)
      })
    }

    /* Формируем сообщение для отправки устройству */
    if (handler.Argument !== 'NoSend') {
      WebSocketStore.sendPacket(handler.Header, handler.Argument, {
        DevSN,
        ModuleSN: selectedModule?.ModuleSN,
        Data: packetValue,
      })
    }
  }
</script>

<!-- Блок кнопок для выбора конкретного модуля в изделии -->
{#if currentDevice}
  <UI.Carousel>
    {#each currentDevice.Modules as module, index (module)}
      {@const color = selectedModule && selectedModule.ModuleSN === module.ModuleSN ? 'blue' : 'gray'}
      <div
        class="{expandedBlock === index
          ? 'w-140 min-w-140'
          : 'w-70 min-w-70'} transform duration-300 h-16 flex rounded-2xl border-3 bg-(--back-color) overflow-hidden"
        role="banner"
        style="box-shadow: 0 0 5px 3px var(--{color}-color); border: 1px solid var(--{color}-color);"
        onmouseenter={(e) => (e.currentTarget.style.boxShadow = `0 0 10px 3px var(--${color}-color)`)}
        onmouseleave={(e) => (e.currentTarget.style.boxShadow = `0 0 5px 3px var(--${color}-color)`)}
      >
        <button
          class="m-1 mx-auto flex justify-between items-center w-full cursor-pointer"
          onclick={() => {
            if (DevSN) WebSocketStore.sendPacket('GET', 'ModuleConfig', { ClientID: DevSN, DevSN, ModuleSN: module.ModuleSN })
            selectedModule = module
          }}
        >
          <div class="mt-1 ml-1 flex h-12 w-12 shrink-0 items-center justify-center">
            <img src={module.Icon} alt="Device Icon" class="h-full w-full object-cover" />
          </div>
          <div class="mr-2 flex flex-col items-end">
            <h5 class="flex items-center whitespace-nowrap">
              {module?.ModuleName.slice(0, 15)}
              {#if expandedBlock === index}
                | {$t('dashboard.devfw')}: {module.ModuleFW}
              {/if}
            </h5>
            <p class="flex w-fit text-sm whitespace-nowrap gap-0.5">
              {#if expandedBlock === index}
                | {module?.ModuleSN}
              {/if}
            </p>
          </div>
        </button>
        <button
          class="w-6 bg-(--blue-color) cursor-pointer [&_svg]:h-full [&_svg]:max-h-full [&_svg]:w-full {expandedBlock === index
            ? '[&_svg]:rotate-90'
            : ''}"
          onclick={() => (expandedBlock = expandedBlock === index ? null : index)}><Arrow /></button
        >
      </div>
    {:else}
      <p class="font-semibold">{$t('dashboard.notmodules')}</p>
    {/each}
  </UI.Carousel>
{/if}

<!-- Область построения UI модуля -->
<div
  class="mt-2 h-full rounded-2xl p-2 overflow-y-auto
  {selectedModule && selectedModule.UIBlocks ? 'bg-(--back-color)/50' : ''}"
>
  {#if selectedModule && selectedModule.UIBlocks}
    <div class="grid w-full items-end gap-2" style="grid-template-columns: repeat({UIAreaCols}, minmax(0, 1fr))">
      {#each selectedModule.UIBlocks.filter((c) => !c.parentId) as component (component.id)}
        {@render Components(component, false)}
      {/each}
    </div>
  {/if}
</div>
<!-- Статус устройства -->
<div class="flex h-10 w-full items-center justify-center rounded-2xl bg-(--back-color)/50 font-mono">
  {StatusData?.Title}
  {StatusData?.Title && StatusData?.Message && ':'}
  {StatusData?.Message}
</div>

{#snippet Components(component: UI.UIComponent, fixedHeight: boolean)}
  <div
    class={component.type === 'Accordion' ? '' : 'flex flex-col justify-end'}
    style="grid-area: {component.position.row} / {component.position.col} / span {component.type === 'Accordion'
      ? 1
      : component.position.height} / span {component.position?.width};
            {fixedHeight
      ? `height: ${component.type === 'Accordion' ? 'auto' : component.position.height * 6 + 'rem'} !important; min-height: 6rem;`
      : component.type === 'Map'
        ? `height: ${component.position.height * 6}rem;`
        : ''}"
  >
    {#if component.type === 'Accordion'}
      <UI.Accordion {...component.properties as UI.IAccordionProps}>
        {#each (selectedModule?.UIBlocks ?? []).filter((c) => c.parentId === component.parentId + component.id) as comp, i (`${component.id}-${comp.parentId}-${i}`)}
          {@render Components(comp, (component.properties as UI.IAccordionProps).image ? true : false)}
        {/each}
      </UI.Accordion>
    {:else if component.type === 'Tabs'}
      <UI.Tabs
        {...component.properties as UI.ITabsProps}
        {Components}
        apiArray={(selectedModule?.UIBlocks ?? []).filter((c) => c.parentId === component.parentId + component.id)}
      />
    {:else if component.type === 'Button'}
      <UI.Button
        {...component.properties as UI.IButtonProps}
        onClick={() => {
          const dynamicKey = `${selectedModule?.ModuleSN}|${component.properties.id}`
          handleUIComponentEvent(component.eventHandler, dynamicKey, null)
        }}
      />
    {:else if component.type === 'Input'}
      <UI.Input
        {...component.properties as UI.IInputProps}
        value={$DeviceStore.dynamicValues[`${selectedModule?.ModuleSN}|${component.properties.id}`] as number | string}
        onUpdate={(value) => {
          const dynamicKey = `${selectedModule?.ModuleSN}|${component.properties.id}`
          handleUIComponentEvent(component.eventHandler, dynamicKey, value)
        }}
      />
    {:else if component.type === 'Select'}
      <UI.Select
        {...component.properties as UI.ISelectProps}
        value={(() => {
          let currentValue
          if ((component.properties as UI.ISelectProps).bitMode) {
            const rangeLength = (component.properties as UI.ISelectProps).range!.end - (component.properties as UI.ISelectProps).range!.start + 1
            currentValue =
              ($DeviceStore.dynamicValues[`${selectedModule?.ModuleSN}|${component.properties.id}`] as number) &
              ((Math.pow(2, rangeLength) - 1) << (component.properties as UI.ISelectProps).range!.start)
          } else {
            currentValue = $DeviceStore.dynamicValues[`${selectedModule?.ModuleSN}|${component.properties.id}`] ?? ''
          }

          return {
            id: component.properties.id ?? '',
            name: (() => {
              const currentOption = currentValue
              const externalOptions = $DeviceStore.dynamicValues[`${selectedModule?.ModuleSN}|${component.properties.id}-S`]
              const componentOptions = (component.properties as UI.ISelectProps).options || []
              const validOptions: UI.ISelectOption[] = Array.isArray(externalOptions) ? externalOptions : componentOptions
              const selectedOption = validOptions.find((option: UI.ISelectOption) => option.value === currentOption)
              return selectedOption ? selectedOption.name : ''
            })(),
            value: $DeviceStore.dynamicValues[`${selectedModule?.ModuleSN}|${component.properties.id}`],
          }
        })()}
        options={(() => {
          const optionKey = `${selectedModule?.ModuleSN}|${component.properties.id}-S`
          const externalOptions = $DeviceStore.dynamicValues[optionKey]
          if (Array.isArray(externalOptions)) {
            return externalOptions.map((item) => ({
              id: item.id || crypto.randomUUID(),
              name: item.name || '',
              value: item.value,
              class: item.class,
            }))
          }
          if (Array.isArray((component.properties as UI.ISelectProps).options)) {
            return (component.properties as UI.ISelectProps).options?.map((opt) => ({
              id: opt.id || crypto.randomUUID(),
              name: opt.name || '',
              value: opt.value,
              class: opt.class,
            }))
          }
          return []
        })()}
        onUpdate={(value: UI.ISelectOption) => {
          const dynamicKey = `${selectedModule?.ModuleSN}|${component.properties.id}`
          let currentValue
          if ((component.properties as UI.ISelectProps).bitMode) {
            const rangeLength = (component.properties as UI.ISelectProps).range!.end - (component.properties as UI.ISelectProps).range!.start + 1
            const oldValue =
              ($DeviceStore.dynamicValues[`${selectedModule?.ModuleSN}|${component.properties.id}`] as number) &
              ((Math.pow(2, rangeLength) - 1) << (component.properties as UI.ISelectProps).range!.start)
            currentValue =
              ($DeviceStore.dynamicValues[`${selectedModule?.ModuleSN}|${component.properties.id}`] as number) ^ (oldValue ^ (value.value as number))
          } else currentValue = value?.value as string | number | boolean | object | number[] | null

          handleUIComponentEvent(component.eventHandler, dynamicKey, currentValue)
        }}
      />
    {:else if component.type === 'Switch'}
      <UI.Switch
        {...component.properties as UI.ISwitchProps}
        value={$DeviceStore.dynamicValues[`${selectedModule?.ModuleSN}|${component.properties.id}`] as number}
        onChange={(value: number) => {
          const dynamicKey = `${selectedModule?.ModuleSN}|${component.properties.id}`
          handleUIComponentEvent(component.eventHandler, dynamicKey, value)
        }}
      />
    {:else if component.type === 'ColorPicker'}
      <UI.ColorPicker
        {...component.properties as UI.IColorPickerProps}
        value={$DeviceStore.dynamicValues[`${selectedModule?.ModuleSN}|${component.properties.id}`] as number[]}
        onChange={(value: number[]) => {
          const dynamicKey = `${selectedModule?.ModuleSN}|${component.properties.id}`
          handleUIComponentEvent(component.eventHandler, dynamicKey, value)
        }}
      />
    {:else if component.type === 'Slider'}
      <UI.Slider
        {...component.properties as UI.ISliderProps}
        value={$DeviceStore.dynamicValues[`${selectedModule?.ModuleSN}|${component.properties.id}`] as number | [number, number]}
        onUpdate={(value: number | [number, number]) => {
          const dynamicKey = `${selectedModule?.ModuleSN}|${component.properties.id}`
          handleUIComponentEvent(component.eventHandler, dynamicKey, value)
        }}
      />
    {:else if component.type === 'TextField'}
      <UI.TextField {...component.properties as UI.ITextFieldProps} />
    {:else if component.type === 'ProgressBar'}
      <UI.ProgressBar
        {...component.properties as UI.IProgressBarProps}
        value={$DeviceStore.dynamicValues[`${selectedModule?.ModuleSN}|${component.properties.id}`] as number}
      />
    {:else if component.type === 'Graph'}
      <UI.Graph
        {...component.properties as UI.IGraphProps}
        streamingData={{ data: $DeviceStore.dynamicValues[`${selectedModule?.ModuleSN}|${component.properties.id}`] as UI.IGraphDataObject[] }}
      />
    {:else if component.type === 'Table'}
      <UI.Table
        {...component.properties as UI.ITableProps<object>}
        body={(() => {
          const originalData = $DeviceStore.dynamicValues[`${selectedModule?.ModuleSN}|${component.properties.id}`] as
            | Record<string, unknown>[]
            | undefined
          if (!originalData) return []
          const selectColumns = ((component.properties as UI.ITableProps<object>).header ?? []).filter(
            (col): col is UI.ITableHeader<object> & { action: { type: 'select'; select: { key: string } } } =>
              col.action?.type === 'select' && col.action?.select?.key != null,
          )
          if (selectColumns.length === 0) return originalData

          return originalData.map((row) => {
            const newRow = { ...row }
            for (const col of selectColumns) {
              const selectKey = col.action!.select!.key
              const valueKey = col.key
              newRow[valueKey] = $DeviceStore.dynamicValues[`${newRow[selectKey]}|${valueKey}`]
            }

            return newRow
          })
        })()}
        onClick={(eventHandler) => handleUIComponentEvent(eventHandler, null, null)}
      />
    {:else if component.type === 'FileAttach'}
      <UI.FileAttach {...component.properties as UI.IFileAttachProps} onChange={(event) => handleFileUpload(event)} />
    {:else if component.type === 'Map'}
      <UI.Map
        {...component.properties as UI.IMapProps}
        data={$DeviceStore.dynamicValues[`${selectedModule?.ModuleSN}|${component.properties.id}`] as UI.IDeviceGNSS}
      />
    {:else if component.type === 'Joystick'}
      <UI.Joystick
        {...component.properties as UI.IJoystickProps}
        onUpdate={(value) => {
          const dynamicKey = `${selectedModule?.ModuleSN}|${component.properties.id}`
          handleUIComponentEvent(component.eventHandler, dynamicKey, value)
        }}
      />
    {/if}
  </div>
{/snippet}
