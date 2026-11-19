// On a phone that is not paired yet: the code shown on the computer (Settings, Phone remote, or
// 'huysyncctl remote pair'), typed in, pairs it.
import { useState } from 'react';

import { useHuysync } from '../api/HuysyncContext';
import { Button, Card, Heading, Text, TextInput } from '../ui/kit';

export function PairForm() {
  const { pair } = useHuysync();
  const [code, setCode] = useState('');
  const [why, setWhy] = useState<string | null>(null);
  return (
    <Card padding={5} data-testid="pair-form">
      <Heading level={3}>Pair this phone</Heading>
      <Text color="secondary">
        On the computer, open HuygenSync, Settings, Phone remote, and choose Pair a phone (or run huysyncctl remote pair). Scan the code it shows, or type it here.
      </Text>
      <div className="hs-row" style={{ alignItems: 'flex-end' }}>
        <TextInput label="Pairing code" value={code} onChange={setCode} placeholder="K7Q2-MX9P" />
        <Button
          label="Pair"
          variant="primary"
          isDisabled={code.replace(/[-\s]/g, '').length < 8}
          clickAction={async () => setWhy(await pair(code))}
        />
      </div>
      {why && <Text color="secondary" size="sm">{why}</Text>}
    </Card>
  );
}
